/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SETTINGS_H
#define SETTINGS_H

#include "hwconfig.h"
#include <stdbool.h>

/* Keys to program (Settings > Custom Keys): those of a radio with replay, or
 * CONFIG_PROG_KEYS; P1 too where it has a torch, or CONFIG_P1_KEY */
#if defined(CONFIG_REPLAY) && !defined(CONFIG_PROG_KEYS)
#define CONFIG_PROG_KEYS
#endif
#if defined(CONFIG_TORCH) && !defined(CONFIG_P1_KEY)
#define CONFIG_P1_KEY
#endif

typedef enum
{
    TIMER_OFF =  0,
    TIMER_5S  =  1,
    TIMER_10S =  2,
    TIMER_15S =  3,
    TIMER_20S =  4,
    TIMER_25S =  5,
    TIMER_30S =  6,
    TIMER_1M  =  7,
    TIMER_2M  =  8,
    TIMER_3M  =  9,
    TIMER_4M  = 10,
    TIMER_5M  = 11,
    TIMER_15M = 12,
    TIMER_30M = 13,
    TIMER_45M = 14,
    TIMER_1H  = 15
}
display_timer_t;

/* Dimmed display: this % of the brightness, unless set (settings.dimLevel) */
#define DIM_LEVEL_DEFAULT 20
#define DIM_LEVEL_MIN 5
#define DIM_LEVEL_MAX 90
#define DIM_LEVEL_STEP 10 /* Up / down: 5, 10, 20 ... 90 */

/* The battery on the top bar (settings.batteryStyle) */
enum batteryStyle
{
    BATTERY_ICON_PERCENT = 0, /* Icon, the percentage beside it */
    BATTERY_ICON = 1,
    BATTERY_PERCENT = 2,
    BATTERY_PERCENT_IN_ICON = 3,
};

/** What the P2 key does (settings.p2Key) */
enum p2Key
{
    P2_REPLAY = 0,  // Instant replay of the last call
    P2_MONITOR,     // Squelch open while held
    P2_REVERSE,     // Listen on the transmit frequency while held
    P2_SCAN,        // Scan on or off
    P2_DUAL_WATCH,  // Dual-Watch on or off
    P2_POWER,       // High / low power
    P2_LOCK,        // Lock the keys
    P2_SPECTRUM,    // The spectrum view
    P2_NONE,        // Nothing
    P2_TORCH,       // The torch on top of the radio (P1's, also for P2)
    P2_TG_HOLD,     // T mode: hold the talkgroup heard, or release it;
                    // the torch in the other modes
    P2_DW_SWAP,     // Dual-Watch: transmit on A or B, in turn
    P2_STEP,        // The VFO step: the next one
    P2_ZONES,       // The zones list, to pick one (memory mode)
    P2_KEEP_FREQ,   // Mode change keeps the VFO frequency: on or off
    P2_CHAN_VFO,    // Channel / VFO mode, in turn (red's short default)
    P2_TETRA_FINDER, // The TETRA finder (as Menu > TETRA finder)
    P2_TONE_SCAN,   // FM: find the tone or code a station sends
    P2_SKIP,        // Memory mode: scanning passes over the channel, or not
    P2_WEATHER,     // The weather channels (CONFIG_WEATHER)
    P2_KEYS
};
/* enum p2Key is the action list of every programmable key (P1 and P2,
 * short and long) */

/** What the P1 key does (settings.p1Key) */
enum p1Key
{
    P1_TORCH = 0,   // The torch on top of the radio
    P1_HOLD,        // T mode: hold the talkgroup heard, or release it;
                    // the torch in the other modes
    P1_NONE,        // Nothing
    P1_KEYS
};

typedef struct
{
    uint8_t brightness;           // Display brightness
    uint8_t contrast;             // Display contrast
    uint8_t sqlLevel;             // Squelch level
    uint8_t voxLevel;             // VOX level, every mode that sends, 0 off
    int8_t  utc_timezone;         // Timezone, in units of half hours
    bool    gps_enabled;          // GPS active
    char    callsign[10];         // Plaintext callsign
    uint8_t display_timer   : 4,  // Standby timer
            m17_can         : 4;  // M17 CAN
    uint8_t vpLevel         : 3,  // Voice prompt level
            vpPhoneticSpell : 1,  // Phonetic spell enabled
            macroMenuLatch  : 1,  // Automatic latch of macro menu
            tetraAfcOff     : 1,  // TETRA frequency correction off
            _reserved       : 2;
    bool    m17_can_rx;           // Check M17 CAN on RX
    char    m17_dest[10];         // M17 destination
    bool    showBatteryIcon;      // Battery display true: icon, false: percentage
    bool    gpsSetTime;           // Use GPS to ajust RTC time
    char    M17_meta_text[53];    // M17 Meta Text to send
    int16_t tetraAfcOffset;       // TETRA frequency correction learned, Hz
#ifdef CONFIG_TETRA
    /*
     * Zero means the default for each: settings stored by a firmware without
     * these fields read back as zeros. After tetraAfcOffset, so that the
     * settings stored by sp5wwp's C62 firmware, which ends there, read the
     * same.
     */
    uint8_t tetraFollowOff   : 1,  // Do not follow calls to other carriers
            tetraRoamOff     : 1,  // Do not move between cells by itself
            tetraAlarmOff    : 1,  // No beep at the start of an alarm call
            tetraFilterReset : 1,  // Start each time with the filter TG All
            tetraJoinOff     : 1,  // Do not join calls late on other carriers
            tetraSaveCalls   : 2,  // Calls saved: 0 none, 1 all, 2 marked,
                                   // 3 in the filter (TetraCallRec.h)
            tetraLastCallOff : 1;  // Line 1 empty, not the last call
    uint8_t tetraFilter;          // Talkgroup filter last picked
#endif
#ifdef CONFIG_ROGER_BEEP
    uint8_t rogerBeep;            // Roger beep style, every mode, 0 off
    uint8_t talkPermit;           // Talk permit tone style, every mode, 0 off
#endif
#ifdef CONFIG_SCAN
    uint8_t scanResume;           // Scan resume, 0 carrier (ui_default.h)
#endif
#ifdef CONFIG_VOX
    uint8_t voxDelay;             // VOX hang time, index (core/vox.h)
#endif
#ifdef CONFIG_BCAST_FM
    uint16_t bcastFreq;           // Broadcast FM station, 100 kHz units
    uint16_t bcastPreset[9];      // Saved stations, 100 kHz units, 0 empty
#ifdef CONFIG_BCAST_AM
    uint8_t  bcastBand;           // Band in use (core/bcast.h)
    uint16_t bcastKhz[3];         // Station of each AM band, kHz
    uint16_t bcastAmPreset[9];    // Saved AM stations, kHz, 0 empty
#ifdef CONFIG_BCAST_SSB
    uint32_t bcastSsbHz[2];       // Station of LSB and of USB, Hz
    uint32_t bcastSsbPreset[9];   // Saved: Hz, + 1 if USB, 0 empty
#endif
#endif
#endif
#ifdef CONFIG_DTMF
    uint8_t txHash1750;           // # while transmitting: 0 DTMF #, 1 1750 Hz
#endif
#ifdef CONFIG_SETTINGS_NR_GAP
    /* Were the AI noise reduction levels (removed): kept, unused, so that
     * the settings stored after them stay in place */
    uint8_t _nrReserved[2];
#endif
#ifdef CONFIG_DMR_RX
    /* Zero means show all, as for the TETRA fields */
    uint8_t dmrSlotFilter    : 2,  // DMR timeslot received: 0 both, 1 or 2
            dmrTxSlot        : 1,  // DMR timeslot sent: 0 TS1, 1 TS2 (with
                                   // C62_DMR_TX_TDMA_DIRECT; was reserved)
            _dmrReserved     : 5;
    uint8_t dmrColourCode;        // DMR colour code shown: 0 any, else CC + 1
#endif
    uint8_t dimTimer;             // Dim the display after, display_timer_t;
                                  // zero (off) in settings stored before it
    uint8_t dimLevel;             // Dimmed brightness, % of the brightness;
                                  // 0 for the default (DIM_LEVEL_DEFAULT)
    uint16_t memChannel;          // Memory channel in use, + 1, to start on
                                  // it again; 0 in VFO mode
    /*
     * DMR transmission, kept in every build (unused without CONFIG_DMR_TX):
     * a build without them used to save its later settings over them. Zero
     * means the default, as for the TETRA fields.
     */
    uint8_t  dmrTxCc;             // Colour code sent + 1, 0 for CC1
    uint32_t dmrTxTg;             // Talkgroup called, 0 the built-in one
    uint32_t dmrTxId;             // This radio's ID, 0 the built-in one
    /* Were DMR's own talk permit, roger beep, VOX level and hang time:
     * unused since those are general settings (talkPermit, rogerBeep,
     * voxLevel, voxDelay), kept so that the settings after them stay */
    uint8_t  dmrTalkPermit;
    uint8_t  dmrRogerBeep;
    uint8_t  dmrVoxLevel;
    uint8_t  dmrVoxDelay;
    uint8_t  saveModes;           // Calls saved, bit (1 << mode) for FM,
                                  // DMR, M17, NXDN (TETRA: tetraSaveCalls)
    uint8_t  batteryStyle  : 2,   // Top bar battery, enum batteryStyle
             _unusedBars   : 1,   // Was the signal bars' switch (removed)
             scanAllModes  : 1,   // Memory scan: FM, M17, DMR and NXDN
                                  // channels, not just the mode in use
             busyLockout   : 1,   // PTT refused while the channel is busy
                                  // (core/busy_lockout.h); was reserved
             keyGuideOff   : 1,   // Tall screens: no guide to the keys on
                                  // the main screens, the footer instead
             keyGuideOne   : 1,   // It has one row, not two
             _topReserved  : 1;
    /* NXDN, zero as before they were added */
    uint8_t  nxdnRan;             // NXDN RAN shown: 0 any, else RAN + 1
    uint8_t  nxdnNoFollow  : 1,   // Trunked: stay on the control channel
             nxdnHideEnc   : 1,   // Encrypted calls not shown or saved
             aprsArea      : 4,   // APRS frequency (aprs_hz(), ui_default.h)
             _nxdnReserved : 2;
    /* NXDN transmission, in every build; zero means the default */
    uint8_t  nxdnTxRan;           // RAN sent + 1, 0 for RAN 1
    uint16_t nxdnTxTg;            // Talkgroup called, 0 for 1
    uint16_t nxdnTxId;            // This radio's unit ID, 0 for 1
    /* P25, zero as before they were added */
    uint8_t  p25NoFollow   : 1,   // Trunked: stay on the control channel
             p25HideEnc    : 1,   // Encrypted calls not shown or played
             p25Listed     : 1,   // Trunked: only listed talkgroups followed
             _p25Reserved  : 5;
    /* Modes turned off, zero (all on) as before it was added */
    uint8_t  modesOff;            // Bit (1 << mode): long 5, scan and the
                                  // saved calls pass over it (not FM)
    /* Speaker boost, zero (none) as before it was added */
    uint8_t  spkBoost;            // 0, 1, 2: x1, x2, x4 (shown as 1 to 3)
    /* P25 transmission, in every build; zero means the built-in one */
    uint16_t p25TxTg;             // Talkgroup called, 0 the built-in one
    uint32_t p25TxId;             // This radio's ID, 0 the built-in one
    /* Range scan and Dual-Watch (core/scan_watch.h), zero (off) as before
     * they were added */
    uint32_t scanRangeLo;         // VFO scan from, Hz; 0: the band's start
    uint32_t scanRangeHi;         // VFO scan to, Hz; 0: the band's end
    uint8_t  scanRangeStep;       // VFO scan step: freq_steps[n - 1], 0 the
                                  // VFO's own
    uint8_t  dwEnabled;           // Dual-Watch on; 2: Triple-Watch
    uint32_t dwFreq;              // Dual-Watch frequency, Hz; 0 none
    /* Modes 8 and up turned off (YSF), zero (all on) as before it was
     * added: modesOff holds modes 0 to 7 */
    uint8_t  modesOff2;           // Bit (1 << (mode - 8))
    /* The P1 key, zero (the torch) as before it was added */
    uint8_t  p1Key;               // enum p1Key
    /* Settings rework, zero (as before) when they were added */
    uint8_t  bootSound;           // Startup sound style, 0 Motorola
    uint8_t  p2Key;               // enum p2Key, 0 replay
    uint8_t  txTimeout;           // Transmit stops after: 0 never, else
                                  // tx_timeouts[n - 1] seconds
    uint8_t  autoLock;            // Keys lock after this many seconds idle
                                  // on the main screens; 0 never
    uint8_t  keyBeep;             // 1: a beep for each key
    uint8_t  lowBatPct;           // Low battery warning at this %; 0 none
    char     bootMsg[17];         // A line under the splash; empty none
    /* Programmable keys, short and long: an enum p2Key + 1, zero (as
     * before they were added) for p1Key's short press and nothing long */
    uint8_t  p1Short;
    uint8_t  p1Long;
    uint8_t  p2Long;              // 0: stops a replay if P2 is Replay
    /* Zero (as before) when added */
    uint8_t  txOff;               // 1: no transmitting at all, any mode
    uint8_t  keypadLight;         // 0 dims with the screen, 1 full, 2 off
    /* Zero (as before) when added */
    uint8_t  vfoKeepFreq;         // 1: the VFO keeps its frequency on a
                                  // mode change; 0: each mode's own
    uint8_t  redShort;            // Red's short press, enum p2Key + 1;
                                  // 0: Channel / VFO
    uint8_t  redLong;             // Red held, enum p2Key + 1; 0: Scan (in
                                  // T mode, search for the best signal)
    uint8_t  tetraFreqAlways;     // T mode: the frequency on the bottom
                                  // line in memory mode too (0: VFO only)
    uint8_t  tetraHuntOff;        // T mode: 1: no hunt for a cell by itself
                                  // when none is found (0: hunts)
    uint8_t  tetraHuntSpan;       // T mode hunt nearby: 0 +-5 MHz, 1 +-2,
                                  // 2 +-10; a typed range: tetraHuntLo
    uint8_t  tetraCellHide;       // T mode cell line, HIDE bits (0: all
                                  // shown): bit0 country, bit1 network,
                                  // bit2 location area; bit3: the network
                                  // as its code alone ("2013"), no country
    /* FM only, zero (off) as before they were added */
    uint8_t  fmScrambler;         // Voice scrambler (frequency inversion):
                                  // 0 off, 1 to FM_SCRAMBLER_CODES a code
    uint8_t  fmVsc;               // Voice squelch: 1 the audio is heard only
                                  // while it sounds like speech
    /* TETRA finder > Scan range, zero (not set) as before they were added:
     * tetraHunt_range() says what is hunted then */
    uint32_t tetraHuntLo;         // From, Hz
    uint32_t tetraHuntHi;         // To, Hz
    uint8_t  nxdnRate;            // NXDN in VFO mode: 0 NXDN48, 1 NXDN96. A
                                  // memory channel has its own (state.nxdn96)
    uint8_t  dpmrCode;            // dPMR channel code received: 0 any, else
                                  // the code + 1 (1 to 64)
    /* dPMR transmit (protocols/DPMR/DpmrTx.h), zero when added */
    uint8_t  dpmrTxCode;          // Channel code sent + 1; 0: the one the
                                  // standard gives the frequency
    uint32_t dpmrTxTo;            // ID called, 24 bits; 0: talkgroup 000000*
    uint32_t dpmrTxId;            // This radio's ID, 24 bits; 0: 0000001
    /* Zero (as before) when added */
    int8_t   micGain;             // Microphone, every mode, steps of 3 dB
                                  // up or down (MIC_GAIN_MAX)
    char     dstarRpt[8];         // D-STAR repeater and its module letter
                                  // ("VE3YYZ B"), no zero if 8; empty direct
    char     dstarUr[8];          // D-STAR called station; empty CQCQCQ
    uint32_t twFreq;              // Triple-Watch: the third frequency, Hz;
                                  // 0 none (dwEnabled 2)
    uint8_t  tetraRxFilter;       // The correction of the receiver's highs
                                  // that decoded last (TetraRestore.h) + 1
#ifdef CONFIG_SIDES
    uint16_t sideChannel[2];      // Dual-Watch's B and C on a memory channel,
                                  // its place in the list + 1. 0: on their
                                  // frequency, dwFreq and twFreq
    uint8_t  sideZone[2];         // The zone each is in + 1, 0 for all
    uint16_t listChannels;        // How many the channel list had: the saved
                                  // channels come after them
#endif
#ifdef CONFIG_ACARS
    uint8_t  acarsAt;             // Menu > Aircraft's frequency
                                  // (_ui_acarsHz()), 0 131.550
#endif
#ifdef CONFIG_MORSE_ID
    uint8_t  morseIdOff;          // 1: no call signs read from Morse
#endif
#ifdef CONFIG_EXTRA_RAM
    uint8_t  extraRamAsked;       // 1: its page was opened by itself at a
                                  // start (ui_init()), once
#endif
}
__attribute__((packed)) settings_t;

/** The most settings.dwEnabled can be */
#ifdef CONFIG_TRIPLE_WATCH
#define DW_MAX 2
#else
#define DW_MAX 1
#endif

/** settings.micGain goes from -MIC_GAIN_MAX to MIC_GAIN_MAX */
#define MIC_GAIN_MAX 4

/** Whether this radio has a programmable key's action */
static inline bool settings_keyActExists(uint8_t act)
{
    switch (act) {
#ifndef CONFIG_REPLAY
        case P2_REPLAY:
#endif
#ifndef CONFIG_TORCH
        case P2_TORCH:
#endif
#if !defined(CONFIG_CHLIST) \
    || (defined(CONFIG_MEMCH_MENU) && !defined(CONFIG_MEMZONE))
        case P2_ZONES: /* Without the channel list's editor, none */
#endif
#ifndef CONFIG_TETRA
        case P2_TETRA_FINDER:
#endif
#ifndef CONFIG_WEATHER
        case P2_WEATHER:
#endif
#ifdef CONFIG_NO_TX
        case P2_POWER:
#endif
        case P2_KEYS:
            return false;
        default:
            return act < P2_KEYS;
    }
}

/* The actions this radio has, numbered from 0 for the menus to go through */
static inline uint8_t settings_keyActs(void)
{
    uint8_t n = 0;
    for (uint8_t a = 0; a < P2_KEYS; a++)
        n += settings_keyActExists(a);
    return n;
}

static inline uint8_t settings_keyActAt(uint8_t index)
{
    for (uint8_t a = 0; a < P2_KEYS; a++)
        if (settings_keyActExists(a) && index-- == 0)
            return a;
    return P2_NONE;
}

static inline uint8_t settings_keyActIndex(uint8_t act)
{
    uint8_t n = 0;
    for (uint8_t a = 0; a < act && a < P2_KEYS; a++)
        n += settings_keyActExists(a);
    return n;
}

/** The action that many steps after another, around the end */
static inline uint8_t settings_keyActStep(uint8_t act, int step)
{
    const int n = settings_keyActs();
    return settings_keyActAt(
        (uint8_t)(((settings_keyActIndex(act) + step) % n + n) % n));
}

/** P1's short press, an enum p2Key (p1Short, else the older p1Key) */
static inline uint8_t settings_p1Short(const settings_t *s)
{
    if (s->p1Short != 0 && s->p1Short <= P2_KEYS)
        return (uint8_t)(s->p1Short - 1);
#ifndef CONFIG_TORCH
    return P2_DW_SWAP;
#endif
    if (s->p1Key == P1_HOLD)
        return P2_TG_HOLD;
    return (s->p1Key == P1_NONE) ? P2_NONE : P2_TORCH;
}

/** The keys of new or reset settings: P1 the zones and, long, the torch;
 *  P2 replay and, long, talkgroup hold */
static inline void settings_defaultKeys(settings_t *s)
{
#if !defined(CONFIG_REPLAY) || defined(CONFIG_REPLAY_COMPACT)
    /* No torch or zones, and replay only with more memory: which side of
     * Dual-Watch and, long, Dual-Watch itself; monitor and, long, talkgroup hold */
    s->p1Short = P2_DW_SWAP + 1;
    s->p1Long = P2_DUAL_WATCH + 1;
    s->p2Key = P2_MONITOR;
    s->p2Long = 0;
    return;
#endif
    s->p1Short = P2_ZONES + 1;
    s->p1Long = P2_TORCH + 1;
    s->p2Key = P2_REPLAY;
    s->p2Long = P2_TG_HOLD + 1;
}

/** On a radio with more power than its case can cool for long, a key held by
 * mistake does not transmit for more than 3 minutes */
static inline void settings_defaultTx(settings_t *s)
{
#ifdef CONFIG_TX_GUARD
    s->txTimeout = 4;
#else
    (void)s;
#endif
}

/** A long press, an enum p2Key (p1Long, p2Long; 0 nothing) */
/** Red's short press, an enum p2Key (0 stored: Channel / VFO) */
static inline uint8_t settings_redShort(const settings_t *s)
{
    return (s->redShort != 0 && s->redShort <= P2_KEYS)
         ? (uint8_t)(s->redShort - 1) : P2_CHAN_VFO;
}

/** Red held, an enum p2Key (0 stored: Scan) */
static inline uint8_t settings_redLong(const settings_t *s)
{
    return (s->redLong != 0 && s->redLong <= P2_KEYS)
         ? (uint8_t)(s->redLong - 1) : P2_SCAN;
}

static inline uint8_t settings_keyLong(uint8_t v)
{
    return (v != 0 && v <= P2_KEYS) ? (uint8_t)(v - 1) : P2_NONE;
}

/** Whether a mode is turned off (modesOff, modesOff2) */
static inline bool settings_modeOff(const settings_t *s, uint8_t mode)
{
    if (mode < 8)
        return (s->modesOff >> mode) & 1;
    if (mode < 16)
        return (s->modesOff2 >> (mode - 8)) & 1;
    return false;
}

/** Turn a mode off or on (modesOff, modesOff2) */
static inline void settings_setModeOff(settings_t *s, uint8_t mode, bool off)
{
    uint8_t *bits = (mode < 8) ? &s->modesOff : &s->modesOff2;
    uint8_t bit = (uint8_t)(1u << (mode & 7));
    if (mode >= 16)
        return;
    if (off)
        *bits |= bit;
    else
        *bits &= (uint8_t)~bit;
}


static const settings_t default_settings =
{
    100,                          // Brightness
#ifdef CONFIG_SCREEN_CONTRAST
    CONFIG_DEFAULT_CONTRAST,      // Contrast
#else
    255,                          // Contrast
#endif
    4,                            // Squelch level, 4 = S3
    0,                            // Vox level
    0,                            // UTC Timezone
    false,                        // GPS enabled
    "N0CALL",                     // Default callsign
    TIMER_30S,                    // 30 seconds
    0,                            // M17 CAN
    0,                            // Voice prompts off
    0,                            // Phonetic spell off
    1,                            // Automatic latch of macro menu enabled
    0,                            // TETRA frequency correction on
    0,                            // not used
    false,                        // Check M17 CAN on RX
    "",                           // Empty M17 destination
    false,                        // Display battery icon
#ifdef CONFIG_GPS_CLOCK
    true,                         // Update RTC with GPS
#else
    false,                        // Update RTC with GPS
#endif
    "OpenRTX",                    // Default M17 meta text
    0,                            // No TETRA frequency correction learned
#ifdef CONFIG_TETRA
    0,                            // Follow calls
    0,                            // Cell tracking
    0,                            // Alarm beep
    0,                            // Keep the talkgroup filter
    0,                            // Join calls late
    0,                            // Do not save calls
    0,                            // not used
    0,                            // Talkgroup filter: All
#endif
#ifdef CONFIG_ROGER_BEEP
    0,                            // No roger beep
    0,                            // No talk permit tone
#endif
#ifdef CONFIG_SCAN
    0,                            // Scan resumes when the signal has gone
#endif
#ifdef CONFIG_VOX
    1,                            // VOX hang time 1 s
#endif
#ifdef CONFIG_BCAST_FM
    1000,                         // 100.0 MHz
    { 0 },                        // No stations saved
#ifdef CONFIG_BCAST_AM
    0,                            // FM
    { 1000, 999, 6000 },          // AM stations tuned first, kHz
    { 0 },                        // No AM stations saved
#ifdef CONFIG_BCAST_SSB
    { 7100000, 14200000 },        // LSB and USB stations tuned first
    { 0 },                        // None of theirs saved
#endif
#endif
#endif
#ifdef CONFIG_DTMF
    0,                            // # sends DTMF # while transmitting
#endif
#ifdef CONFIG_SETTINGS_NR_GAP
    { 0 },                        // not used
#endif
#ifdef CONFIG_DMR_RX
    0,                            // Both timeslots
    0,                            // not used
    0,                            // Any colour code
#endif
    TIMER_OFF,                    // Display never dimmed
    0,                            // Dimmed to the default level
    0,                            // Started in VFO mode
    0,                            // DMR colour code 1
    0,                            // DMR built-in talkgroup
    0,                            // DMR built-in ID
    0,                            // DMR no talk permit tone
    0,                            // DMR no roger beep
    0,                            // DMR VOX off
    1,                            // DMR VOX hang time 1 s
    0,                            // No calls saved
    0,                            // Battery icon and percentage
    0,                            // not used
    0,                            // Memory scan: the mode in use
    0,                            // No busy lockout
    0,                            // Key guide shown
    0,                            // With two rows
    0,                            // not used
    0,                            // NXDN any RAN
    0,                            // NXDN trunked calls followed
    0,                            // NXDN encrypted calls shown
    0,                            // not used
    0,                            // NXDN RAN 1 sent
    0,                            // NXDN talkgroup 1 called
    0,                            // NXDN unit ID 1
    0,                            // P25 trunked calls followed
    0,                            // P25 encrypted calls shown
    0,                            // not used
    0,                            // All modes on
};

#endif /* SETTINGS_H */
