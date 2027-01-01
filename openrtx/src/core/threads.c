/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include <pthread.h>
#include "core/ui.h"
#include "core/state.h"
#include "core/threads.h"
#include "core/tx_band.h"
#include "core/airband.h"
#ifdef CONFIG_ACARS
#include "core/fm_data.h"
#endif
#include "core/graphics.h"
#include "interfaces/platform.h"
#include "interfaces/delays.h"
#ifdef CONFIG_TETRA
#include "protocols/TETRA/TetraStatus.h"
#endif
#include "interfaces/radio.h"
#include "core/event.h"
#include "rtx/rtx.h"
#include <string.h>
#include "core/utils.h"
#include "core/input.h"
#include "core/backup.h"
#include "core/gps.h"
#include "core/voicePrompts.h"

#if defined(PLATFORM_TTWRPLUS)
#include "pmu.h"
#endif

/* Mutex for concurrent access to RTX state variable */
pthread_mutex_t rtx_mutex;

/**
 * \internal Thread managing user input and UI
 */

/**
 * A channel's tone for the rtx configuration: a CTCSS frequency, or with
 * CONFIG_DCS a DCS code (core/cps.h, RTX_TONE_DCS).
 */
static uint16_t toneConfig(uint8_t index, bool dcs, bool inverted)
{
#ifdef CONFIG_DCS
    if (dcs)
        return RTX_TONE_DCS | (inverted ? RTX_TONE_DCS_INV : 0)
             | dcs_code[index % DCS_CODE_NUM];
#else
    (void)dcs;
    (void)inverted;
#endif
    return ctcss_tone[index % CTCSS_FREQ_NUM];
}

#ifdef CONFIG_SIDES
/** Dual-Watch: B or C tuned, with all of its own settings, and what the
 * second receiver is on. Locked by the caller. */
static void sidesConfig(rtxStatus_t *cfg)
{
    cfg->second.hz = 0;
    if (state.channel.mode != OPMODE_FM || state.weather)
        return;
    const channel_t *ch =
        (state.sideTuned != 0) ? &ui_sides.ch[state.sideTuned - 1] : NULL;
    if (ch != NULL && state.watchHz == ch->rx_frequency) {
        cfg->bandwidth = ch->bandwidth;
        cfg->am = ch->am;
        cfg->txPower = ch->power;
        cfg->txFrequency = ch->tx_frequency;
        cfg->rxToneEn = ch->fm.rxToneEn && !ch->am;
        cfg->rxTone = toneConfig(ch->fm.rxTone, ch->rxDcs, ch->rxDcsInv);
        cfg->txToneEn = ch->fm.txToneEn && !ch->am;
        cfg->txTone = toneConfig(ch->fm.txTone, ch->txDcs, ch->txDcsInv);
        cfg->txDisable = ch->rx_only || ch->am || state.txDisable
                      || state.txTimedOut || state.settings.txOff
                      || !state.watchTxOk || !txBand_rated(ch->tx_frequency);
    }
    if (state.sideSecond == SIDE_NONE)
        return;
    ch = (state.sideSecond != 0) ? &ui_sides.ch[state.sideSecond - 1]
                                 : &state.channel;
    cfg->second.hz = ch->rx_frequency;
    cfg->second.bandwidth = ch->bandwidth;
    cfg->second.am = ch->am;
    cfg->second.sqlLevel = state.secondSql;
    cfg->second.rxToneEn = ch->fm.rxToneEn && !ch->am;
    cfg->second.rxTone = toneConfig(ch->fm.rxTone, ch->rxDcs, ch->rxDcsInv);
}
#endif

void *ui_threadFunc(void *arg)
{
    (void) arg;

    kbd_msg_t   kbd_msg;
    rtxStatus_t rtx_cfg = { 0 };
    bool        sync_rtx = true;
    long long   time     = 0;

    #ifdef CONFIG_BOOT_SPLASH_MAP
    // The rest of the splash animation, before the first screen is drawn over it
    ui_splashFinish();
    #endif

    // Load initial state and update the UI
    ui_saveState();
    ui_updateGUI();

    // Keep the splash screen for one second  before rendering the new UI screen
    #ifndef CONFIG_BOOT_SPLASH_MAP
    sleepFor(1u, 0u);
    #endif
    gfx_render();

    while(state.devStatus != SHUTDOWN)
    {
        time = getTick();

        if(input_scanKeyboard(&kbd_msg))
        {
            ui_pushEvent(EVENT_KBD, kbd_msg.value);
        }

        pthread_mutex_lock(&state_mutex);   // Lock r/w access to radio state
        ui_updateFSM(&sync_rtx);            // Update UI FSM
#ifdef CONFIG_TETRA
        // The cell received in T mode, kept as the VFO (state.h); forgotten
        // when a channel or frequency is picked
        if(sync_rtx)
            state.tetraCellHz = 0;
        else if(state.channel.mode == OPMODE_TETRA)
        {
            uint32_t cell = tetraStatus_cellFreq();
            if(cell != 0)
                state.tetraCellHz = cell;
        }
#endif
        ui_saveState();                     // Save local state copy
        pthread_mutex_unlock(&state_mutex); // Unlock r/w access to radio state

        vp_tick();                           // continue playing voice prompts in progress if any.
#ifdef CONFIG_REPLAY_SAVED
        ui_saveStep(); // A call or picture being saved, unlocked
#endif

#if defined(C62_REMOTE) || defined(C62_PCLINK_DEBUG)
        // The remote control or the debug console changed the channel
        extern volatile bool ui_rtxSyncRequest;
        if(ui_rtxSyncRequest)
        {
            ui_rtxSyncRequest = false;
            sync_rtx = true;
        }
#endif

        // If synchronization needed take mutex and update RTX configuration
        if(sync_rtx)
        {
            pthread_mutex_lock(&rtx_mutex);
            rtx_cfg.opMode      = state.channel.mode;
            rtx_cfg.bandwidth   = state.channel.bandwidth;
            rtx_cfg.rxFrequency = state.channel.rx_frequency;
            rtx_cfg.txFrequency = state.channel.tx_frequency;
            rtx_cfg.txPower     = state.channel.power;
            rtx_cfg.sqlLevel    = state.settings.sqlLevel;
            rtx_cfg.rxToneEn    = state.channel.fm.rxToneEn;
            rtx_cfg.rxTone      = toneConfig(state.channel.fm.rxTone,
                                             state.channel.rxDcs,
                                             state.channel.rxDcsInv);
            rtx_cfg.txToneEn    = state.channel.fm.txToneEn;
            rtx_cfg.txTone      = toneConfig(state.channel.fm.txTone,
                                             state.channel.txDcs,
                                             state.channel.txDcsInv);
            rtx_cfg.toneEn      = state.tone_enabled;
            /* AM: receive only, no tones */
            rtx_cfg.am = (state.channel.mode == OPMODE_FM)
                         && state.channel.am;
            if (rtx_cfg.am) {
                rtx_cfg.bandwidth = BW_25;
                rtx_cfg.rxToneEn = false;
                rtx_cfg.txToneEn = false;
            }

            // Enable Tx if channel allows it and we are in UI main screen
            rtx_cfg.txDisable = state.channel.rx_only || state.txDisable
                                || state.txTimedOut || state.settings.txOff
                                || !txBand_rated(state.channel.tx_frequency)
                                || rtx_cfg.am;
#ifdef CONFIG_FM_TX_ONLY
            /* A build with DMR sending (make DMR_TX=1) sends that too */
            if (state.channel.mode != OPMODE_FM
#ifdef CONFIG_DMR_TX
                && state.channel.mode != OPMODE_DMR
#endif
#if defined(CONFIG_M17) && !defined(CONFIG_M17_RX_ONLY)
                && state.channel.mode != OPMODE_M17
#endif
#ifdef CONFIG_P25_TX /* The RT-950's DV_SEND */
                && state.channel.mode != OPMODE_P25
                && state.channel.mode != OPMODE_NXDN
                && state.channel.mode != OPMODE_YSF
                && state.channel.mode != OPMODE_DSTAR
                && state.channel.mode != OPMODE_DPMR
#endif
            )
                rtx_cfg.txDisable = true;
#endif

#ifdef CONFIG_SCAN
            // Dual-Watch looking at, or stopped on, its frequency
            if (state.watchHz != 0) {
                rtx_cfg.rxFrequency = state.watchHz;
                rtx_cfg.txFrequency = state.watchHz;
                rtx_cfg.rxToneEn = false;
                rtx_cfg.txToneEn = false;
                // B has no mode of its own: AM in the air band
                rtx_cfg.am = airBand_watchAm(state.watchHz,
                                             state.channel.rx_frequency,
                                             state.channel.am);
                rtx_cfg.bandwidth = rtx_cfg.am ? BW_25
                                               : state.channel.bandwidth;
                if (!state.watchTxOk || !txBand_rated(state.watchHz)
                    || rtx_cfg.am)
                    rtx_cfg.txDisable = true;
            }
#ifdef CONFIG_SIDES
            sidesConfig(&rtx_cfg);
#endif
#ifdef CONFIG_WEATHER
            if (state.weather) {
                rtx_cfg.opMode = OPMODE_FM;
                rtx_cfg.bandwidth = BW_25;
                rtx_cfg.am = false;
#ifdef CONFIG_ACARS
                /* Aircraft send in AM */
                rtx_cfg.am = fmData_wantsAm();
#endif
                rtx_cfg.txDisable = true;
            }
#endif
#ifdef CONFIG_FOX_HUNT
            if (state.fox != 0) {
                // Never sends. Once tuned, as the watch block above does:
                // the channel's own width and demodulator
                rtx_cfg.txDisable = true;
                if (state.watchHz != 0) {
                    rtx_cfg.am = airBand_watchAm(state.watchHz,
                                                 state.channel.rx_frequency,
                                                 state.channel.am);
                    rtx_cfg.bandwidth = rtx_cfg.am ? BW_25
                                                   : state.channel.bandwidth;
                }
            }
            rtx_cfg.fox = state.fox;
#endif
#endif

            // Copy new M17 CAN, source and destination addresses
            rtx_cfg.can = state.settings.m17_can;
            rtx_cfg.canRxEn = state.settings.m17_can_rx;
            strncpy(rtx_cfg.source_address,      state.settings.callsign, 10);
            strncpy(rtx_cfg.destination_address, state.settings.m17_dest, 10);

            pthread_mutex_unlock(&rtx_mutex);

            rtx_configure(&rtx_cfg);
            sync_rtx = false;
        }

        // Update UI and render on screen, if necessary
        if(ui_updateGUI() == true)
        {
            gfx_render();
        }

        // 40Hz update rate for keyboard and UI
        time += 25;
        sleepUntil(time);
    }

    ui_terminate();
    gfx_terminate();

    return NULL;
}

/**
 * \internal Thread managing the device and update the global state variable.
 */
void *main_thread(void *arg)
{
    (void) arg;

    long long time = 0;

    #if defined(CONFIG_GPS)
    const struct gpsDevice *gps = platform_initGps();
    if(gps != NULL)
        state.gpsDetected = true;
    #endif

    while(state.devStatus != SHUTDOWN)
    {
        time = getTick();

        #if defined(PLATFORM_TTWRPLUS)
        pmu_handleIRQ();
        #endif

        // Check if power off is requested
        pthread_mutex_lock(&state_mutex);
        if(platform_pwrButtonStatus() == false)
            state.devStatus = SHUTDOWN;
        pthread_mutex_unlock(&state_mutex);

        // Run GPS task
        #if defined(CONFIG_GPS)
        gps_task(gps);
        #endif

        // Run state update task
        state_task();

        // Run this loop once every 5ms
        time += 5;
        sleepUntil(time);
    }

    return NULL;
}

/**
 * \internal Thread for RTX management.
 */
void *rtx_threadFunc(void *arg)
{
    (void) arg;

    rtx_init(&rtx_mutex);

    while(state.devStatus == RUNNING)
    {
        rtx_task();
    }

    rtx_terminate();

    return NULL;
}

/**
 * \internal This function creates all the system tasks and mutexes.
 */
void create_threads()
{
    // Create RTX state mutex
    pthread_mutex_init(&rtx_mutex, NULL);

    // Create rtx radio thread
    pthread_attr_t rtx_attr;
    pthread_attr_init(&rtx_attr);

    #if defined(CONFIG_STATIC_STACKS)
    static uint8_t rtx_thread_stack[RTX_THREAD_STKSIZE]
        __attribute__((aligned(8)));
    pthread_attr_setstack(&rtx_attr, rtx_thread_stack, RTX_THREAD_STKSIZE);
    // Second of the kernel's priorities, after decoded speech (0); the UI
    // keeps the default, the last
    struct sched_param rtx_param = { .sched_priority = 1 };
    pthread_attr_setschedparam(&rtx_attr, &rtx_param);
    #elif !defined(__ZEPHYR__)
    pthread_attr_setstacksize(&rtx_attr, RTX_THREAD_STKSIZE);
    #else
    void *rtx_thread_stack = malloc(RTX_THREAD_STKSIZE * sizeof(uint8_t));
    pthread_attr_setstack(&rtx_attr, rtx_thread_stack, RTX_THREAD_STKSIZE);
    #endif

    #ifdef _MIOSIX
    // Max priority for RTX thread when running with miosix rtos
    struct sched_param param;
    param.sched_priority = THREAD_PRIO_HIGH;
    pthread_attr_setschedparam(&rtx_attr, &param);
    #endif

    pthread_t rtx_thread;
    pthread_create(&rtx_thread, &rtx_attr, rtx_threadFunc, NULL);

    // Create UI thread
    pthread_attr_t ui_attr;
    pthread_attr_init(&ui_attr);

    #if defined(CONFIG_STATIC_STACKS)
    static uint8_t ui_thread_stack[UI_THREAD_STKSIZE]
        __attribute__((aligned(8)));
    pthread_attr_setstack(&ui_attr, ui_thread_stack, UI_THREAD_STKSIZE);
    #elif !defined(__ZEPHYR__)
    pthread_attr_setstacksize(&ui_attr, UI_THREAD_STKSIZE);
    #elif defined(CONFIG_UI_STACK_SECTION)
    // In that section (on the C62, PSRAM), out of the heap that Codec2 and
    // the other threads' stacks need
    static uint8_t ui_thread_stack[UI_THREAD_STKSIZE]
        __attribute__((section(CONFIG_UI_STACK_SECTION), aligned(8)));
    pthread_attr_setstack(&ui_attr, ui_thread_stack, UI_THREAD_STKSIZE);
    #else
    void *ui_thread_stack = malloc(UI_THREAD_STKSIZE * sizeof(uint8_t));
    pthread_attr_setstack(&ui_attr, ui_thread_stack, UI_THREAD_STKSIZE);
    #endif

    pthread_t ui_thread;
    pthread_create(&ui_thread, &ui_attr, ui_threadFunc, NULL);
}
