/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef STATE_H
#define STATE_H

#include "core/datatypes.h"
#include "core/settings.h"
#include <pthread.h>
#include <stdbool.h>
#include "core/cps.h"
#include "core/gps.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Part of this structure has been commented because the corresponding
 * functionality is not yet implemented.
 * Uncomment once the related feature is ready
 */
typedef struct {
    uint8_t devStatus;
    datetime_t time;
    uint16_t v_bat;
    uint8_t charge;
    rssi_t rssi;
    uint8_t volume;

    uint8_t ui_screen;
    uint8_t tuner_mode;

    uint16_t channel_index;
    int32_t listIndex;       // The channel loaded last, its place in the
                             // whole list: state_listChannel()
    uint16_t channel_number; // Shown in memory mode: its place among
                             // the channels of its mode, from 1
    channel_t channel;
    channel_t vfo_channel;
    bool bank_enabled;
    uint16_t bank;
    uint8_t rtxStatus;
    bool tone_enabled;

    bool emergency;
    settings_t settings;
    gps_t gps_data;
    bool gps_set_time;
    bool gpsDetected;
    bool backup_eflash;
    bool restore_eflash;
    bool txDisable;
    bool txTimedOut;     // Transmit > TX timeout passed: off until PTT lets go
    bool txBusy;         // Transmit > Busy lockout: off until PTT lets go
    uint8_t dwSide;      // Dual-Watch: the main side, 0 A (the channel), 1 B
                         // (Watch freq), 2 C (Triple-Watch's)
    uint8_t step_index;
#ifdef CONFIG_SCAN
    // Dual-Watch (core/scan_watch.h): while not 0, the radio is on this
    // frequency instead of the channel's, no tones; txOk: PTT may transmit
    // there (something was heard)
    uint32_t watchHz;
    bool watchTxOk;
#ifdef CONFIG_SIDES
    // B and C are in ui_sides
    uint8_t sideTuned;      // 0 A, 1 B, 2 C: watchHz is its frequency
    uint8_t sideSecond;     // On the second receiver; SIDE_NONE
    uint8_t secondSql;      // Its squelch: Monitor does not open it
#define SIDE_NONE 0xff
#endif
#ifdef CONFIG_WEATHER
    bool weather; // watchHz is a weather channel or APRS's: FM, 25 kHz, in
                  // any mode
#endif
#ifdef CONFIG_FOX_HUNT
    uint8_t fox; // Fox hunt: 0 off, else 1 + gain, + 0x80 with its tone
#endif
#endif
#ifdef CONFIG_TETRA
    // T mode: main carrier of the cell received last, Hz, 0 if none since
    // the channel was picked. Stored as the VFO, so that the radio starts on
    // the cell it was on, not the channel picked before cell tracking moved
    uint32_t tetraCellHz;
#endif
#ifdef CONFIG_NXDN_RX
    // N mode is NXDN96 (9600 bit/s): the channel's rate on a memory
    // channel, settings.nxdnRate in VFO mode. Not kept over a power off
    bool nxdn96;
#endif
} state_t;

#ifdef CONFIG_SIDES
/** Dual-Watch's B and C, a memory channel or their frequency. The UI thread's
 * only (ui.c _ui_sidesLoad()): not in state_t, of which there are two */
extern struct uiSides {
    channel_t ch[2];
    uint16_t number[2]; /**< As channel_number; 0: not a memory channel */
} ui_sides;
#endif

extern const uint32_t freq_steps[];
extern const size_t n_freq_steps;

/**
 * A frequency step in kHz as text, without the unit: "12.5", "6.25", "5",
 * "3.125", "8.33".
 *
 * @param buf: where to write the text.
 * @param len: size of buf.
 * @param st: the step, Hz.
 */
void freq_stepKhz(char *buf, size_t len, uint32_t st);

enum TunerMode {
    VFO = 0,
    CH,
    SCAN,
    CHSCAN,
};

enum RtxStatus {
    RTX_OFF = 0,
    RTX_RX,
    RTX_TX,
};

enum DeviceStatus {
    PWROFF = 0,
    STARTUP,
    RUNNING,
    DATATRANSFER,
    SHUTDOWN,
};

extern state_t state;
extern pthread_mutex_t state_mutex;

/**
 * Initialise radio state mutex and radio state variable, reading the
 * informations from device drivers.
 */
void state_init();

/**
 * Terminate the radio state saving persistent settings to flash and destroy
 * the state mutex.
 */
void state_terminate();

/**
 * Update radio state fetching data from device drivers.
 */
void state_task();

#ifdef CONFIG_NVM_SAVE_ON_CHANGE
/**
 * Number of times settings and VFO were saved since boot, by the periodic
 * save that follows a change (CONFIG_NVM_SAVE_ON_CHANGE).
 */
extern uint32_t state_nvmSaves;

/**
 * Save settings and VFO 1 s after they last changed instead of 5 s: on
 * leaving the settings menu, so a power off soon after keeps them.
 */
void state_requestQuickSave();
#endif

/**
 * The channel list's channel the radio is on, for its keys. Not by name
 * alone: several can have the same one, and another's key, or none, would be
 * used.
 *
 * @param mode: operating mode of the channel.
 * @return its index in the list, -1 for a VFO.
 */
int state_listChannel(uint8_t mode);

#ifdef CONFIG_DV_TX
/**
 * Where a D-STAR transmission goes: the channel's own repeater (RPT() in
 * the list), else Settings > General's; and the station called.
 *
 * @param rpt: the repeater and its module, 8 characters; empty for direct.
 * @param ur: the station called, CQCQCQ for everyone.
 */
void state_dstarRoute(char rpt[9], char ur[9]);
#endif

/**
 * Reset the fields of radio state containing user settings and VFO channel.
 */
void state_resetSettingsAndVfo();

#ifdef __cplusplus
} // extern "C"
#endif

#endif /* STATE_H */
