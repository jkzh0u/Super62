/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifdef CONFIG_CHEDITS
#include "core/chedits.h"
#include "core/scan_skip.h"
#include "rtx/rtx.h"
#include "protocols/DV/DvTx.h"
#endif
#include "core/ui.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "core/event.h"
#include "core/state.h"
#include "core/freq_step.h"
#include "core/battery.h"
#include "hwconfig.h"
#ifdef CONFIG_CHLIST
#include "core/chlist.h"
#endif
#include "interfaces/platform.h"
#include "interfaces/nvmem.h"
#include "interfaces/delays.h"
#ifdef CONFIG_NVM_SAVE_ON_CHANGE
#include "core/crc.h"
#endif
#include "core/fm_privacy.h"
#ifdef CONFIG_VOX
#include "core/vox.h"
#endif

state_t state;
pthread_mutex_t state_mutex;
static long long int lastUpdate = 0;

// Commonly used frequency steps, expressed in Hz. Settings.scanRangeStep
// stores an index into this table: new steps go at the end (3.125 kHz, the
// NXDN raster; 8333 is 8.33 kHz, the air band's raster: core/freq_step.h).
const uint32_t freq_steps[] = { 1000,  5000,  6250,  7500,  10000, 12500,
                                15000, 20000, 25000, 50000, 100000, 3125,
                                FREQ_STEP_8K33 };
const size_t n_freq_steps = sizeof(freq_steps) / sizeof(freq_steps[0]);

void freq_stepKhz(char *buf, size_t len, uint32_t st)
{
    if (st == FREQ_STEP_8K33)
        snprintf(buf, len, "8.33");
    else if (st % 1000 == 0)
        snprintf(buf, len, "%lu", (unsigned long)(st / 1000));
    else if (st % 10 == 0)
        snprintf(buf, len, "%lu.%02lu", (unsigned long)(st / 1000),
                 (unsigned long)(st % 1000 / 10));
    else
        snprintf(buf, len, "%lu.%03lu", (unsigned long)(st / 1000),
                 (unsigned long)(st % 1000));
}

/*
 * Settings loaded from flash are brought back into range: a field written
 * by another firmware, or by an older layout, must not leave a menu or the
 * receiver with a value it cannot handle. After Ultra62 (ralfstingervip).
 */
static void state_sanitiseSettings(void)
{
    settings_t *s = &state.settings;

    if (s->brightness > 100)
        s->brightness = 100;
    if (s->sqlLevel > 15)
        s->sqlLevel = 15;
    if (s->dimTimer > TIMER_1H)
        s->dimTimer = TIMER_OFF;
    if (s->dimLevel > DIM_LEVEL_MAX)
        s->dimLevel = 0;
    if ((s->utc_timezone < -24) || (s->utc_timezone > 28))
        s->utc_timezone = 0;
#ifdef CONFIG_VOX
    if (s->voxLevel > VOX_LEVELS)
        s->voxLevel = 0;
    if (s->voxDelay >= VOX_DELAYS)
        s->voxDelay = 1;
#endif
#ifdef CONFIG_DMR_RX
    if (s->dmrColourCode > 16)
        s->dmrColourCode = 0;
#endif
    if (s->dmrTxCc > 16)
        s->dmrTxCc = 0;
    if (s->nxdnRan > 64)
        s->nxdnRan = 0;
    if (s->nxdnTxRan > 64)
        s->nxdnTxRan = 0;
    s->nxdnRate = (s->nxdnRate == 1);
    if (s->dpmrCode > 64)
        s->dpmrCode = 0;
    if (s->dpmrTxCode > 64)
        s->dpmrTxCode = 0;
    if (s->dpmrTxTo > 0xFFFFFFu)
        s->dpmrTxTo = 0;
    if (s->dpmrTxId > 0xFFFFFFu)
        s->dpmrTxId = 0;
    if (s->spkBoost > 2)
        s->spkBoost = 0;
    if (s->fmScrambler > FM_SCRAMBLER_CODES)
        s->fmScrambler = 0;
    s->fmVsc = (s->fmVsc != 0);
    if (s->p1Key >= P1_KEYS)
        s->p1Key = P1_TORCH;
    if (s->p2Key >= P2_KEYS)
        s->p2Key = P2_REPLAY;
#if !defined(CONFIG_REPLAY) || defined(CONFIG_REPLAY_COMPACT)
    if (!settings_keyActExists(s->p2Key))
        s->p2Key = P2_MONITOR;
    if (s->p1Short != 0 && !settings_keyActExists((uint8_t)(s->p1Short - 1)))
        s->p1Short = 0;
    if (s->p1Long != 0 && !settings_keyActExists((uint8_t)(s->p1Long - 1)))
        s->p1Long = 0;
#endif
    if (s->bootSound >= 6)
        s->bootSound = 0;
    if (s->txTimeout > 5)
        s->txTimeout = 0;
    s->txOff = (s->txOff != 0);
    if (s->keypadLight > 2)
        s->keypadLight = 0;
    s->keyBeep = (s->keyBeep != 0);
    if (s->micGain < -MIC_GAIN_MAX || s->micGain > MIC_GAIN_MAX)
        s->micGain = 0;
    if (s->lowBatPct > 50)
        s->lowBatPct = 0;
    s->bootMsg[sizeof(s->bootMsg) - 1] = '\0';
    if (s->p1Short > P2_KEYS)
        s->p1Short = 0;
    if (s->p1Long > P2_KEYS)
        s->p1Long = 0;
    if (s->p2Long > P2_KEYS)
        s->p2Long = 0;
    if (s->redShort > P2_KEYS)
        s->redShort = 0;
    if (s->redLong > P2_KEYS)
        s->redLong = 0;
    if (s->scanRangeStep > n_freq_steps)
        s->scanRangeStep = 0;
    if (s->dwEnabled > DW_MAX)
        s->dwEnabled = 1;

    s->callsign[sizeof(s->callsign) - 1] = '\0';
    s->m17_dest[sizeof(s->m17_dest) - 1] = '\0';
    s->M17_meta_text[sizeof(s->M17_meta_text) - 1] = '\0';
}

void state_init()
{
    pthread_mutex_init(&state_mutex, NULL);
    state.listIndex = -1;

    /*
     * Try loading settings from nonvolatile memory and default to sane values
     * in case of failure.
     */
    if (nvm_readSettings(&state.settings) < 0) {
        state.settings = default_settings;
        settings_defaultKeys(&state.settings);
        settings_defaultTx(&state.settings);
    }

#ifdef CONFIG_P25_TX
    /*
     * P25 transmit's talkgroup and radio ID, not set yet: start from DMR's
     * (Settings > DMR), copied once. They are separate settings from then
     * on; with DMR's not set either they stay 0, the built-in ones.
     */
    if ((state.settings.p25TxTg == 0) && (state.settings.dmrTxTg != 0)
        && (state.settings.dmrTxTg <= 65535u))
        state.settings.p25TxTg = (uint16_t)state.settings.dmrTxTg;
    if ((state.settings.p25TxId == 0) && (state.settings.dmrTxId != 0))
        state.settings.p25TxId = state.settings.dmrTxId & 0xFFFFFFu;
#endif

    /*
     * Try loading VFO configuration from nonvolatile memory and default to sane
     * values in case of failure.
     */
    if (nvm_readVfoChannelData(&state.channel) < 0) {
        state.channel = cps_getDefaultChannel();
    }

    /*
     * The VFO is stored from the current channel, maybe a receive-only one
     * of a channel list: the VFO itself can always transmit
     */
    state.channel.rx_only = 0;

#ifdef CONFIG_CHEDITS
    /* The memory channels' edits (core/chedits.h) */
    chedits_init();
    scanSkip_init();
#endif

/*
     * Initialise remaining fields
     */
#ifdef CONFIG_RTC
    state.time = platform_getCurrentTime();
#endif
    state.v_bat = platform_getVbat();
    state.charge = battery_getCharge(state.v_bat);
    state.rssi = -127.0f;
    state.volume = platform_getVolumeLevel();

    state.channel_index = 0; // Set default channel index (it is 0-based)
    state.bank_enabled = false;
    state.rtxStatus = RTX_OFF;
    state.emergency = false;
    state.txDisable = false;
    state.txTimedOut = false;
    state.txBusy = false;
    state.dwSide = 0;
#ifdef CONFIG_SIDES
    state.sideSecond = SIDE_NONE;
#endif
    state.step_index = 5; // Default frequency step 12.5kHz

    state_sanitiseSettings();
}

/**
 * The channel stored as the VFO: the one in use, or in T mode the cell it
 * was last received on (state.tetraCellHz).
 */
static channel_t vfoToStore(void)
{
    channel_t vfo = state.channel;
    /* On a memory channel (settings.memChannel), the VFO is kept apart */
    if ((state.settings.memChannel != 0)
        && (state.vfo_channel.rx_frequency != 0)) {
        vfo = state.vfo_channel;
        return vfo;
    }
#ifdef CONFIG_TETRA
    if ((vfo.mode == OPMODE_TETRA) && (state.tetraCellHz != 0)) {
        vfo.rx_frequency = state.tetraCellHz;
        vfo.tx_frequency = state.tetraCellHz;
        vfo.name[0] = '\0';
    }
#endif
    return vfo;
}

int state_listChannel(uint8_t mode)
{
#ifdef CONFIG_CHLIST
    const channel_t *ch = &state.channel;
    struct chlistChannel c;
    int32_t i = state.listIndex;
    /* Still that channel? Following a trunked system moves it off its
     * frequency; without a name the frequency must say so */
    if (i >= 0 && chlist_channel((size_t)i, &c) && c.mode == mode
        && strncmp(c.name, ch->name, sizeof(ch->name) - 1) == 0
        && (ch->name[0] != '\0' || c.rxHz == ch->rx_frequency))
        return (int)i;
    return chlist_find(ch->name, sizeof(ch->name), mode);
#else
    (void)mode;
    return -1;
#endif
}

#ifdef CONFIG_DV_TX
void state_dstarRoute(char rpt[9], char ur[9])
{
    const settings_t *s = &state.settings;

    dstarTx_callsign(s->dstarUr, sizeof(s->dstarUr), ur);
    if (ur[0] == '\0')
        strcpy(ur, "CQCQCQ  ");
    rpt[0] = '\0';
#ifdef CONFIG_CHLIST
    struct chlistChannel c;
    int i = state_listChannel(OPMODE_DSTAR);
    if (i >= 0 && chlist_channel((size_t)i, &c)
        && chlist_dstarRpt(chlist_dstarWord(c.rxTone, c.txTone,
                                            (uint8_t)c.toneFlags, c.spare),
                           rpt))
        return;
#endif
    dstarTx_callsign(s->dstarRpt, sizeof(s->dstarRpt), rpt);
    /* No module typed: the usual one of the band (B 70 cm, C 2 m) */
    if (rpt[0] != '\0' && rpt[7] == ' ')
        rpt[7] = (state.channel.tx_frequency < 300000000) ? 'C' : 'B';
}
#endif

void state_terminate()
{
    // Never store a brightness of 0 to avoid booting with a black screen
    if (state.settings.brightness == 0) {
        state.settings.brightness = 5;
    }

    channel_t vfo = vfoToStore();
    nvm_writeSettingsAndVfo(&state.settings, &vfo);
    pthread_mutex_destroy(&state_mutex);
}

#ifdef CONFIG_NVM_SAVE_ON_CHANGE
/*
 * Settings and VFO saved some seconds after they last changed, for radios
 * where saving at power off is not reliable.
 */
#define SAVE_CHECK_MS 1000
#define SAVE_DELAY_MS 5000
#define SAVE_QUICK_MS 1000  /* After state_requestQuickSave() */
#define SAVE_RETRY_MS 60000 /* After a failed save */

uint32_t state_nvmSaves;
static uint32_t savedCrc;   /* What is stored, or was loaded at boot */
static uint32_t pendingCrc; /* Changed contents waiting to settle */
static long long pendingSince;
static long long lastCheck;
static bool crcKnown;
static volatile bool quickSaveReq;

void state_requestQuickSave()
{
    quickSaveReq = true;
}

static void saveOnChange()
{
    long long now = getTick();
    bool quick = quickSaveReq;
    if (!quick && (now - lastCheck) < SAVE_CHECK_MS)
        return;
    lastCheck = now;

    settings_t settings;
    channel_t vfo;
    pthread_mutex_lock(&state_mutex);
    settings = state.settings;
    vfo = vfoToStore();
    pthread_mutex_unlock(&state_mutex);
    vfo.rx_only = 0; /* As at state_init() */

    // Never store a brightness of 0, as in state_terminate()
    if (settings.brightness == 0)
        settings.brightness = 5;

    uint32_t crc = ((uint32_t)crc_ccitt(&settings, sizeof(settings)) << 16)
                 | crc_ccitt(&vfo, sizeof(vfo));
    if (!crcKnown) {
        savedCrc = pendingCrc = crc;
        crcKnown = true;
        return;
    }
    if (crc == savedCrc) {
        quickSaveReq = false;
        return;
    }
    if (crc != pendingCrc) {
        pendingCrc = crc;
        pendingSince = now;
        return;
    }
    if ((now - pendingSince) < (quick ? SAVE_QUICK_MS : SAVE_DELAY_MS))
        return;

    quickSaveReq = false;
    if (nvm_writeSettingsAndVfo(&settings, &vfo) == 0) {
        savedCrc = crc;
        state_nvmSaves++;
    } else {
        /* Do not hammer the flash: try again later */
        pendingSince = now + SAVE_RETRY_MS - SAVE_DELAY_MS;
    }
}
#endif

void state_task()
{
    // Update radio state once every 100ms
    if ((getTick() - lastUpdate) < 100)
        return;

    lastUpdate = getTick();

#ifdef CONFIG_CHEDITS
    chedits_task();
    scanSkip_task();
#endif

    pthread_mutex_lock(&state_mutex);

    /*
     * Low-pass filtering with a time constant of 10s when updated at 1Hz
     * Original computation: state.v_bat = 0.02*vbat + 0.98*state.v_bat
     * Peak error is 18mV when input voltage is 49mV.
     *
     * NOTE: GD77 and DM-1801 already have an hardware low-pass filter on the
     * vbat pin. Adding also the digital one seems to cause more troubles than
     * benefits.
     */
    uint16_t vbat = platform_getVbat();
#if defined(PLATFORM_GD77) || defined(PLATFORM_DM1801)
    state.v_bat = vbat;
#else
    state.v_bat -= (state.v_bat * 2) / 100;
    state.v_bat += (vbat * 2) / 100;
#endif

    /*
     * Update volume level, as a 50% average between previous value and a new
     * read of the knob position. This gives a good reactivity while preventing
     * the volume level to jitter when the knob is not being moved.
     */
    uint16_t vol = platform_getVolumeLevel() + state.volume;
    state.volume = vol / 2;

    state.charge = battery_getCharge(state.v_bat);
    state.rssi = rtx_getRssi();

#ifdef CONFIG_RTC
    state.time = platform_getCurrentTime();
#endif

    pthread_mutex_unlock(&state_mutex);

    ui_pushEvent(EVENT_STATUS, 0);

#ifdef CONFIG_NVM_SAVE_ON_CHANGE
    saveOnChange();
#endif
}

void state_resetSettingsAndVfo()
{
    state.settings = default_settings;
    settings_defaultKeys(&state.settings);
    settings_defaultTx(&state.settings);
    state.channel = cps_getDefaultChannel();
}
