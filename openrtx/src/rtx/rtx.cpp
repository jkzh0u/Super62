/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/state.h"
#include "core/busy_lockout.h"
#include "core/scan_look.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"
#include "hwconfig.h"
#include <string.h>
#include <new>
#include "interfaces/delays.h"
#include "rtx/rtx.h"
#include "core/audio_codec.h"
#include "interfaces/audio.h"
#ifdef CONFIG_DMR_TX_VOICE
#include "protocols/DMR/DmrTxVoice.h"
#endif
#ifdef CONFIG_REPLAY_COMPACT
#include "core/replay.h"
#endif
#include "rtx/OpMode_FM.hpp"
#include "rtx/OpMode_M17.hpp"
#ifdef CONFIG_TETRA
#include "rtx/OpMode_TETRA.hpp"
#endif
#ifdef CONFIG_DMR_RX
#include "rtx/OpMode_DMR.hpp"
#ifdef CONFIG_NXDN_RX
#include "rtx/OpMode_NXDN.hpp"
#endif
#ifdef CONFIG_P25_RX
#include "rtx/OpMode_P25.hpp"
#endif
#endif
#if defined(CONFIG_DSTAR) || defined(CONFIG_YSF)
#include "rtx/OpMode_DV.hpp"
#endif
#ifdef CONFIG_DPMR
#include "rtx/OpMode_DPMR.hpp"
#endif

static pthread_mutex_t   *cfgMutex;     // Mutex for incoming config messages
static const rtxStatus_t *newCnf;       // Pointer for incoming config messages
static rtxStatus_t        rtxStatus;    // RTX driver status
static rssi_t             rssi;         // Current RSSI in dBm
static bool               reinitFilter; // Flag for RSSI filter re-initialisation

static OpMode  *currMode;               // Pointer to currently active opMode handler
static OpMode     noMode;               // Empty opMode handler for opmode::NONE
static OpMode_FM  fmMode;               // FM mode handler
#ifdef CONFIG_M17
#ifdef CONFIG_MODE_SECTION
// In the RAM the digital modes share: made anew each time M17 is chosen
alignas(OpMode_M17) static uint8_t m17Room[sizeof(OpMode_M17)]
    CONFIG_MODE_SECTION("m17");
#else
static OpMode_M17 m17Mode;              // M17 mode handler
#endif
#endif
#ifdef CONFIG_TETRA
static OpMode_TETRA tetraMode;          // TETRA mode handler
#endif
#ifdef CONFIG_DMR_RX
static OpMode_DMR dmrMode;              // DMR receive mode handler
#endif
#ifdef CONFIG_NXDN_RX
static OpMode_NXDN nxdnMode;            // NXDN receive mode handler
#endif
#ifdef CONFIG_P25_RX
static OpMode_P25 p25Mode;              // P25 receive mode handler
#endif
#ifdef CONFIG_DSTAR
static OpMode_DV dstarMode(OPMODE_DSTAR); // D-STAR receive mode handler
#endif
#ifdef CONFIG_YSF
static OpMode_DV ysfMode(OPMODE_YSF);   // YSF receive mode handler
#endif
#ifdef CONFIG_DPMR
static OpMode_DPMR dpmrMode;            // dPMR receive mode handler
#endif


void rtx_init(pthread_mutex_t *m)
{
    // Initialise mutex for configuration access
    cfgMutex = m;
    newCnf   = NULL;

    /*
     * Default initialisation for rtx status
     */
    rtxStatus.opMode        = OPMODE_NONE;
    rtxStatus.bandwidth     = BW_25;
    rtxStatus.txDisable     = 0;
    rtxStatus.opStatus      = OFF;
    rtxStatus.rxFrequency   = 430000000;
    rtxStatus.txFrequency   = 430000000;
    rtxStatus.txPower       = 0.0f;
    rtxStatus.sqlLevel      = 1;
    rtxStatus.rxToneEn      = 0;
    rtxStatus.rxTone        = 0;
    rtxStatus.txToneEn      = 0;
    rtxStatus.txTone        = 0;
    rtxStatus.invertRxPhase = false;
    rtxStatus.lsfOk         = false;
    rtxStatus.M17_src[0]    = '\0';
    rtxStatus.M17_dst[0]    = '\0';
    rtxStatus.M17_link[0]   = '\0';
    rtxStatus.M17_refl[0]   = '\0';
    rtxStatus.M17_meta_text[0] = '\0';
    currMode = &noMode;

    /*
     * Initialise low-level platform-specific driver
     */
    radio_init(&rtxStatus);
    radio_updateConfiguration();

    /*
     * Initial value for RSSI filter
     */
    rssi         = radio_getRssi();
    reinitFilter = false;
}

/* The UI's TX timeout choices (ui.c); weak: UIs without them never time out */
extern "C" const uint16_t tx_timeouts[] __attribute__((weak));
extern "C" const uint8_t n_tx_timeouts __attribute__((weak));

/*
 * Transmit > TX timeout, checked here as well as in the UI: PTT held past it
 * sets state.txTimedOut (the UI clears it, and beeps, when PTT is let go).
 */
bool rtx_txBlocked(bool transmitting)
{
    static long long since;
    if(state.settings.txOff)
        return true;
    if(!transmitting)
    {
        since = 0;
        return state.txTimedOut;
    }
    long long now = getTick();
    if(since == 0)
        since = now;
    if(&n_tx_timeouts == NULL)
        return false;
    uint8_t n = state.settings.txTimeout;
    if(n == 0 || n > n_tx_timeouts)
        return false;
    if(now - since >= (long long) tx_timeouts[n - 1] * 1000)
        state.txTimedOut = true;
    return state.txTimedOut;
}

static struct busyLockout lockout;

bool rtx_busyLockout(bool keyed, bool transmitting, bool busy)
{
    bool refused = busyLockout_refuses(&lockout, state.settings.busyLockout,
                                       keyed, transmitting, busy, getTick());
    state.txBusy = refused;
    return refused;
}

void rtx_terminate()
{
    rtxStatus.opStatus = OFF;
    rtxStatus.opMode   = OPMODE_NONE;
    currMode->disable();
    radio_terminate();
}

void rtx_configure(const rtxStatus_t *cfg)
{
    /*
     * NOTE: an incoming configuration may overwrite a preceding one not yet
     * read by the radio task. This mechanism ensures that the radio driver
     * always gets the most recent configuration.
     */

    pthread_mutex_lock(cfgMutex);
    newCnf = cfg;
    pthread_mutex_unlock(cfgMutex);
}

rtxStatus_t rtx_getCurrentStatus()
{
    return rtxStatus;
}

void rtx_task()
{
    // Check if there is a pending new configuration and, in case, read it.
    bool reconfigure = false;
    if(pthread_mutex_trylock(cfgMutex) == 0)
    {
        if(newCnf != NULL)
        {
            // Copy new configuration and override opStatus flags
            uint8_t tmp = rtxStatus.opStatus;
            memcpy(&rtxStatus, newCnf, sizeof(rtxStatus_t));
            rtxStatus.opStatus = tmp;

            reconfigure = true;
            newCnf = NULL;
        }

        pthread_mutex_unlock(cfgMutex);
    }

    static int8_t micGain = 0;
    if(state.settings.micGain != micGain)
    {
        micGain = state.settings.micGain;
        codec_setMicGain(micGain);
#ifdef CONFIG_DMR_TX_VOICE
        dmrTxVoice_setMicGain(micGain);
#endif
#ifdef CONFIG_FM_MIC_GAIN
        audio_setFmMicGain(micGain);
#endif
    }

#ifdef CONFIG_SCAN_LOOK
    // The scan is looking through other channels, and the same mode is given
    // another one (the channel shown moved on): set up once it is over. Now,
    // the look would lose some 10 ms to it each time
    static bool waiting = false;
    if(currMode->getID() == rtxStatus.opMode && scanLook_keeps())
    {
        waiting = waiting || reconfigure;
        reconfigure = false;
    }
    else if(waiting)
    {
        waiting = false;
        reconfigure = true;
    }
    if(reconfigure)
        scanLook_retuned();
#endif

    if(reconfigure)
    {
        // Force TX and RX tone squelch to off for OpModes different from FM.
        if(rtxStatus.opMode != OPMODE_FM)
        {
            rtxStatus.txToneEn = 0;
            rtxStatus.rxToneEn = 0;
        }

        /*
         * Handle change of opMode:
         * - deactivate current opMode and switch operating status to "OFF";
         * - update pointer to current mode handler to the OpMode object for the
         *   selected mode;
         * - enable the new mode handler
         */
        if(currMode->getID() != rtxStatus.opMode)
        {
            // Forward opMode change also to radio driver
            radio_setOpmode(static_cast< enum opmode >(rtxStatus.opMode));

            currMode->disable();
            rtxStatus.opStatus = OFF;
            // The next mode decides anew (TETRA never asks)
            lockout.keyed = false;
            lockout.refused = false;
            state.txBusy = false;

            uint8_t mode = rtxStatus.opMode;
            #ifdef CONFIG_EXTRA_RAM
            // Its memory isn't there: never touch it
            if(rtx_needsExtraRam(mode) && !platform_extraRam())
                mode = OPMODE_NONE;
            #endif

            switch(mode)
            {
                case OPMODE_NONE: currMode = &noMode;  break;
                case OPMODE_FM:   currMode = &fmMode;  break;
                #ifdef CONFIG_M17
                #ifdef CONFIG_MODE_SECTION
                case OPMODE_M17:  currMode = new(m17Room) OpMode_M17(); break;
                #else
                case OPMODE_M17:  currMode = &m17Mode; break;
                #endif
                #endif
                #ifdef CONFIG_TETRA
                case OPMODE_TETRA: currMode = &tetraMode; break;
                #endif
                #ifdef CONFIG_DMR_RX
                case OPMODE_DMR:   currMode = &dmrMode;   break;
                #endif
                #ifdef CONFIG_NXDN_RX
                case OPMODE_NXDN:  currMode = &nxdnMode;  break;
                #endif
                #ifdef CONFIG_P25_RX
                case OPMODE_P25:   currMode = &p25Mode;   break;
                #endif
                #ifdef CONFIG_DSTAR
                case OPMODE_DSTAR: currMode = &dstarMode; break;
                #endif
                #ifdef CONFIG_YSF
                case OPMODE_YSF:   currMode = &ysfMode;   break;
                #endif
                #ifdef CONFIG_DPMR
                case OPMODE_DPMR:  currMode = &dpmrMode;  break;
                #endif
                default:   currMode = &noMode;
            }

            #ifdef CONFIG_REPLAY_COMPACT
            // The calls kept are the mode's own, in memory it leaves free
            replay_setMode(mode);
            #endif
            currMode->enable();
        }

        // Tell radio driver that there was a change in its configuration.
        radio_updateConfiguration();
    }

    bool looking = false;
#ifdef CONFIG_SCAN_LOOK
    // The scan tunes through other channels: no signal of this one
    looking = scanLook_active();
    if(looking)
    {
        rssi = -127;
        reinitFilter = true;
    }
#endif

    /*
     * RSSI update block, run only when radio is in RX mode.
     *
     * RSSI value is passed through a filter with a time constant of 60ms
     * (cut-off frequency of 15Hz) at an update rate of 33.3Hz.
     *
     * The low pass filter skips an update step if a new configuration has
     * just been applied. This is a workaround for the AT1846S returning a
     * full-scale RSSI value immediately after one of its parameters changed,
     * thus causing the squelch to open briefly.
     *
     * Also, the RSSI filter is re-initialised every time radio stage is
     * switched back from TX/OFF to RX. This provides a workaround for some
     * radios reporting a full-scale RSSI value when transmitting.
     */
    if(looking)
    {
        // Read again once the scan is back on a channel
    }
    else if(rtxStatus.opStatus == RX)
    {

        if(!reconfigure)
        {
            if(!reinitFilter)
            {
                /*
                 * Filter RSSI value using 15.16 fixed point math. Equivalent
                 * floating point code is: rssi = 0.74*radio_getRssi() + 0.26*rssi
                 */
                int32_t filt_rssi = radio_getRssi() * 0xBD70    // 0.74 * radio_getRssi
                                  + rssi            * 0x428F;   // 0.26 * rssi
                rssi = (filt_rssi + 32768) >> 16;               // Round to nearest
            }
            else
            {
                rssi = radio_getRssi();
                reinitFilter = false;
            }
        }
    }
    else
    {
        // Reinit required if current operating status is TX or OFF
        reinitFilter = true;
    }

#ifdef CONFIG_SCAN_LOOK
    // The digital modes wait meanwhile (FM closes its audio first, and calls
    // it itself). A new configuration goes to the mode before
    if(looking && !reconfigure && (currMode != &fmMode)
       && (rtxStatus.opStatus == RX))
    {
        // Over: the next pass reads the RSSI before the mode goes on
        if(!scanLook_run())
            sleepFor(0u, 10u);
        return;
    }
#endif

    /*
     * Forward the periodic update step to the currently active opMode handler.
     * Call is placed after RSSI update to allow handler's code have a fresh
     * version of the RSSI level.
     */
    currMode->update(&rtxStatus, reconfigure);
}

rssi_t rtx_getRssi()
{
    return rssi;
}

bool rtx_rxSquelchOpen()
{
    // No mode before rtx_init(): other threads may ask during startup
    if(currMode == nullptr)
        return false;

    return currMode->rxSquelchOpen();
}
