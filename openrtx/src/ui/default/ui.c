/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The graphical user interface (GUI) works by splitting the screen in
 * horizontal rows, with row height depending on vertical resolution.
 *
 * The general screen layout is composed by an upper status bar at the
 * top of the screen and a lower status bar at the bottom.
 * The central portion of the screen is filled by two big text/number rows
 * And a small row.
 *
 * Below is shown the row height for two common display densities.
 *
 *        160x128 display (MD380)            Recommended font size
 *      ┌─────────────────────────┐
 *      │  top_status_bar (16px)  │  8 pt (11 px) font with 2 px vertical padding
 *      │      top_pad (4px)      │  4 px padding
 *      │      Line 1 (20px)      │  8 pt (11 px) font with 4 px vertical padding
 *      │      Line 2 (20px)      │  8 pt (11 px) font with 4 px vertical padding
 *      │                         │
 *      │      Line 3 (40px)      │  16 pt (xx px) font with 6 px vertical padding
 *      │ RSSI+squelch bar (20px) │  20 px
 *      │      bottom_pad (4px)   │  4 px padding
 *      └─────────────────────────┘
 *
 *         128x64 display (GD-77)
 *      ┌─────────────────────────┐
 *      │  top_status_bar (11 px) │  6 pt (9 px) font with 1 px vertical padding
 *      │      top_pad (1px)      │  1 px padding
 *      │      Line 1 (10px)      │  6 pt (9 px) font without vertical padding
 *      │      Line 2 (10px)      │  6 pt (9 px) font with 2 px vertical padding
 *      │      Line 3 (18px)      │  12 pt (xx px) font with 0 px vertical padding
 *      │ RSSI+squelch bar (11px) │  11 px
 *      │      bottom_pad (1px)   │  1 px padding
 *      └─────────────────────────┘
 *
 *         128x48 display (RD-5R)
 *      ┌─────────────────────────┐
 *      │  top_status_bar (11 px) │  6 pt (9 px) font with 1 px vertical padding
 *      ├─────────────────────────┤  1 px line
 *      │      Line 2 (10px)      │  8 pt (11 px) font with 4 px vertical padding
 *      │      Line 3 (18px)      │  8 pt (11 px) font with 4 px vertical padding
 *      └─────────────────────────┘
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include "interfaces/radio.h"
#include "ui/ui_default.h"
#include "ui/ui_places.h"
#include "core/places.h"
#ifdef CONFIG_UI_STATUS_BAR
#include "core/heard.h"
#endif
#include "core/tx_band.h"
#ifdef CONFIG_SSTV_TX
#include "core/sstv_tx.h"
#endif
#include "core/airband.h"
#include "core/freq_step.h"
#include "rtx/rtx.h"
#include "interfaces/platform.h"
#include "interfaces/display.h"
#include "interfaces/cps_io.h"
#include "interfaces/nvmem.h"
#include "interfaces/delays.h"
#include <string.h>
#include "core/scan_skip.h"
#include "core/scan_look.h"
#include "core/scan_sweep.h"
#include "core/scan_zone.h"
#include "core/battery.h"
#include "core/input.h"
#include "core/utils.h"
#include "hwconfig.h"
#include "core/voicePromptUtils.h"
#include "core/beeps.h"
#include "core/roger_beep.h"
#include "core/fm_privacy.h"
#ifdef CONFIG_STARTUP_SOUND
#include "core/startup_sound.h"
#endif
#include "core/vox.h"
#include "core/bcast.h"
#include "core/dtmf.h"
#include "core/replay.h"
#include "core/pictures.h"
#include "interfaces/audio.h"
#include "protocols/TETRA/TetraCallRec.h"
#ifdef CONFIG_FAST_COPY
#include "core/fast_copy.h"
#include "core/fast_copy_sweep.h"
#include "core/fast_copy_ids.h"
#endif
#ifdef CONFIG_SPECTRUM
#include "core/spectrum.h"
#endif
#ifdef CONFIG_MEMCH
#include "core/memch.h"
#endif
#ifdef CONFIG_TETRA
#include "protocols/TETRA/TetraConfig.h"
#include "protocols/TETRA/TetraHunt.h"
#include "protocols/TETRA/TetraIds.h"
#include "protocols/TETRA/TetraStatus.h"
#include "protocols/TETRA/TetraSpeech.h"
#endif
#ifdef CONFIG_DMR_RX
#include "protocols/DMR/DmrStatus.h"
#include "protocols/DMR/DmrSpeech.h"
#endif
#ifdef CONFIG_NXDN_RX
#include "protocols/NXDN/NxdnStatus.h"
#endif
#ifdef CONFIG_P25_RX
#include "protocols/P25/P25Status.h"
#endif
#if defined(CONFIG_DSTAR) || defined(CONFIG_YSF)
#include "protocols/DV/DvStatus.h"
#endif
#ifdef CONFIG_DPMR
#include "protocols/DPMR/DpmrStatus.h"
#endif
#ifdef CONFIG_DMR_TX
#include "protocols/DMR/DmrTx.h"
#endif
#ifdef CONFIG_NXDN_TX
#include "protocols/NXDN/NxdnTx.h"
#endif
#ifdef CONFIG_DPMR_TX
#include "protocols/DPMR/DpmrTx.h"
#endif
#ifdef CONFIG_P25_TX
#include "protocols/P25/P25Tx.h"
#endif
#ifdef CONFIG_CHLIST
#include "core/chlist.h"
#include "core/keyring.h"
#endif
#ifdef CONFIG_CHEDITS
#include "core/chedits.h"
#endif
#if defined(CONFIG_TETRA) && defined(CONFIG_TETRA_LOG)
#include "protocols/TETRA/TetraLog.h"
#endif

/* UI main screen functions, their implementation is in "ui_main.c" */
extern void _ui_drawMainBackground();
extern void _ui_drawMainTop(ui_state_t* ui_state);
extern void _ui_drawVFOMiddle();
extern void _ui_drawMEMMiddle();
extern void _ui_drawVFOBottom();
extern void _ui_drawMEMBottom();
extern void _ui_drawMainVFO(ui_state_t* ui_state);
extern void _ui_drawMainVFOInput(ui_state_t* ui_state);
extern void _ui_drawMainMEM(ui_state_t* ui_state);
/* UI menu functions, their implementation is in "ui_menu.c" */
extern void _ui_drawMenuTop(ui_state_t* ui_state);
extern void _ui_drawMenuBank(ui_state_t* ui_state);
extern void _ui_drawMenuChannel(ui_state_t* ui_state);
#ifdef CONFIG_SCAN
extern void _ui_drawRangeSetup(ui_state_t* ui_state);
extern void _ui_drawScanFound(ui_state_t* ui_state);
#endif
#ifdef CONFIG_M17_CALLS
#include "protocols/M17/M17Calls.h"
#endif
#ifdef UI_CALL_HISTORY
/* In ui_menu.c: Menu > Saved calls */
extern void _ui_drawCallsMenu(ui_state_t *ui_state);
extern int _ui_getCallsMenuEntry(char *buf, uint8_t max_len, uint8_t index);
#endif
/* In ui_menu.c: Menu > Channels by mode */
extern int _ui_channelOfMode(uint8_t mode, uint8_t n);
extern int _ui_channelModeAt(uint8_t n);
extern int _ui_channelModeIndex(uint8_t mode);
extern int _ui_getContactName(char *buf, uint8_t max_len, uint8_t index);
#if defined(CONFIG_CHLIST) && defined(CONFIG_DMR_RX)
extern bool _ui_contactAt(uint8_t mode, uint8_t index, uint32_t *tg,
                          const char **name);
#endif
extern void _ui_drawMenuContacts(ui_state_t* ui_state);
#ifdef CONFIG_GPS
extern void _ui_drawMenuGPS();
extern void _ui_drawSettingsGPS(ui_state_t* ui_state);
#endif
extern void _ui_drawSettingsAccessibility(ui_state_t* ui_state);
extern void _ui_drawMenuSettings(ui_state_t* ui_state);
extern void _ui_drawMenuBackupRestore(ui_state_t* ui_state);
#ifdef UI_TOOLS
extern void _ui_drawMenuTools(ui_state_t* ui_state);
#endif
#ifdef CONFIG_CHLIST_EDIT
extern void _ui_drawMenuProgram(ui_state_t* ui_state);
#endif
extern void _ui_drawMenuBackup(ui_state_t* ui_state);
extern void _ui_drawMenuRestore(ui_state_t* ui_state);
extern void _ui_drawMenuInfo(ui_state_t* ui_state);
extern void _ui_drawMenuAbout(ui_state_t* ui_state);
#if defined(CONFIG_VOX) && defined(CONFIG_MIC_TEST)
extern void _ui_drawMicTest(ui_state_t* ui_state);
extern void _ui_micTestReset(void);
#endif
#ifdef CONFIG_RTC
extern void _ui_drawSettingsTimeDate();
extern void _ui_drawSettingsTimeDateSet(ui_state_t* ui_state);
#endif
extern void _ui_drawSettingsDisplay(ui_state_t* ui_state);
extern void _ui_drawSettingsM17(ui_state_t* ui_state);
extern void _ui_drawSettingsFM(ui_state_t* ui_state);
extern void _ui_drawSettingsVoicePrompts(ui_state_t* ui_state);
extern void _ui_drawSettingsReset2Defaults(ui_state_t* ui_state);
extern void _ui_drawSettingsRadio(ui_state_t* ui_state);
extern void _ui_drawKeyMap(ui_state_t *ui_state);
extern uint8_t _ui_keyMapLines(void);
#ifdef CONFIG_WEATHER
extern void _ui_drawWeather(ui_state_t *ui_state);
#ifdef CONFIG_FM_DATA
#include "core/fm_data.h"
extern void _ui_drawAprsList(ui_state_t *ui_state);
extern void _ui_drawAprsDetail(ui_state_t *ui_state);
extern uint8_t _ui_aprsIndex(const ui_state_t *ui_state);
extern void _ui_drawPagerList(ui_state_t *ui_state);
extern void _ui_drawPagerDetail(ui_state_t *ui_state);
extern uint8_t _ui_pagerIndex(const ui_state_t *ui_state);
extern uint32_t _ui_pagerHz(const ui_state_t *ui_state);
#ifdef CONFIG_ACARS
extern void _ui_drawAircraftList(ui_state_t *ui_state);
extern void _ui_drawAircraftDetail(ui_state_t *ui_state);
extern uint8_t _ui_acarsIndex(const ui_state_t *ui_state);
extern uint32_t _ui_acarsHz(const ui_state_t *ui_state);
extern uint8_t _ui_acarsLines(const ui_state_t *ui_state, uint8_t *shown);
#endif
extern void _ui_drawPictures(ui_state_t *ui_state);
extern void _ui_drawSavedPictures(ui_state_t *ui_state);
#ifdef CONFIG_SSTV_TX
extern void _ui_drawSendPicture(ui_state_t *ui_state, const char *why);
#endif
extern uint32_t _ui_sstvHz(const ui_state_t *ui_state);
static bool _ui_exitStandby(long long now);
#endif
#endif
extern bool _ui_drawMacroMenu(ui_state_t* ui_state);
extern void _ui_reset_menu_anouncement_tracking();
// TODO: get these from ui strings / currentLanguage
const char *const menu_items[] =
{
    "Settings",
#ifndef CONFIG_CHLIST
    "Banks",
#endif
    "Channels",
#ifdef CONFIG_MEMCH_MENU
    CHEDIT_NAME,
#ifdef CONFIG_MEMZONE
    "Zones",
#endif
#endif
#ifdef CONFIG_CHLIST_EDIT
    "Programming",
#endif
    "Contacts",
#ifdef CONFIG_GPS
    "GPS",
#endif
#ifdef CONFIG_REPLAY_COMPACT
    "Replay",
#endif
#ifdef CONFIG_BCAST_AM
    "Broadcast",
#elif defined(CONFIG_BCAST_FM)
    "FM radio",
#endif
#ifdef CONFIG_WEATHER
    "Weather",
#endif
#ifdef CONFIG_FM_DATA
    "APRS",
    "Pagers",
#ifdef CONFIG_ACARS
    "Aircraft",
#endif
#ifdef CONFIG_FM_SSTV
    "Pictures",
#endif
#endif
#ifdef CONFIG_SATELLITES
    "Satellites",
#endif
#ifdef UI_TOOLS
    "Tools",
#endif
#ifdef CONFIG_TETRA
    "Messages",
    "Activity",
#endif
    "Info",
    "About"
};

const char *const settings_items[] =
{
    "Display",
#ifdef CONFIG_RTC
    "Time & Date",
#endif
#ifdef CONFIG_GPS
    "GPS",
#endif
    "General",
    "Sound",
    "Custom Keys",
    "Transmit",
#ifdef CONFIG_SCAN
    "Scan",
#endif
#ifdef CONFIG_M17
    "M17",
#endif
    "FM",
#ifdef CONFIG_TETRA
    "TETRA",
#endif
#ifdef CONFIG_DMR_RX
    "DMR",
#endif
#ifdef CONFIG_NXDN_RX
    "NXDN",
#endif
#ifdef CONFIG_P25_RX
    "P25",
#endif
#ifdef CONFIG_DPMR
    "dPMR",
#endif
    "Accessibility",
#ifdef CONFIG_EXTRA_RAM
    "Extra memory",
#endif
    "Default Settings"
};

const char *const display_items[] =
{
#ifdef CONFIG_SCREEN_BRIGHTNESS
    "Brightness",
#endif
#ifdef CONFIG_SCREEN_CONTRAST
    "Contrast",
#endif
    "Screen off timer",
    "Dim timer",
    "Dim level",
    "Battery",
    "Keypad light",
#ifdef CONFIG_UI_TALL
    "Key guide",
    "Guide rows",
#endif
};

#ifdef CONFIG_GPS
const char *const settings_gps_items[] =
{
    "GPS Enabled",
#ifdef CONFIG_RTC
    "GPS Set Time",
    "UTC Timezone"
#endif
};
#endif

const char *const settings_radio_items[] =
{
    "Offset",
    "Direction",
    "Callsign",
    "Step",
#ifdef CONFIG_SPK_BOOST
    "Speaker boost",
#endif
#ifdef CONFIG_P1_KEY
    KEYROW_P1,
#endif
#ifdef CONFIG_ROGER_BEEP
    "Talk permit",
    "Roger beep",
#endif
#ifdef CONFIG_VOX
    "VOX",
    "VOX delay",
#endif
#ifdef CONFIG_FM_SCRAMBLER
    "Scrambler",
#endif
#ifdef CONFIG_FM_VSC
    "Voice squelch",
#endif
#ifdef CONFIG_MORSE_ID
    "Morse ID",
#endif
#ifdef CONFIG_SCAN
    "Scan resume",
    "Scan",
    "Scan from",
    "Scan to",
    "Scan step",
#ifdef CONFIG_TRIPLE_WATCH
    "Watch",
    "Frequency B",
    "Frequency C",
#else
    "Dual-Watch",
    "Watch freq",
#endif
#endif
#ifdef CONFIG_M17
    "M17 mode",
#endif
#ifdef CONFIG_TETRA
    "TETRA mode",
#endif
#ifdef CONFIG_DMR_RX
    "DMR mode",
#endif
#ifdef CONFIG_NXDN_RX
    "NXDN mode",
#endif
#ifdef CONFIG_P25_RX
    "P25 mode",
#endif
#ifdef CONFIG_DSTAR
    "D-STAR mode",
#endif
#ifdef CONFIG_YSF
    "YSF mode",
#endif
#ifdef CONFIG_DPMR
    "dPMR mode",
#endif
    "Boot message",
    "Low battery",
#ifdef CONFIG_STARTUP_SOUND
    "Boot sound",
#endif
    "Key beep",
    "Voice",
    "Phonetic",
    "Key map",
#ifdef CONFIG_PROG_KEYS
    KEYROW_P2,
#endif
    "Macro Latch",
    "Auto lock",
    "TX timeout",
#ifdef CONFIG_PROG_KEYS
#ifdef CONFIG_P1_KEY
    KEYROW_P1_LONG,
#endif
    KEYROW_P2_LONG,
    KEYROW_RED,
    KEYROW_RED_LONG,
#endif
    "Transmit",
    "Mode change",
    "Mic gain",
    "Busy lockout",
#ifdef CONFIG_DV_TX
    "D-STAR rptr",
    "D-STAR to",
#endif
#ifdef CONFIG_SCAN
    "Skipped",
#endif
};

const char *const settings_m17_items[] =
{
    "Meta Txt",
    "CAN",
    "CAN RX Check",
#ifdef CONFIG_TETRA_CALLREC
    "Save calls",
#endif
};

const char *const settings_fm_items[] =
{
    "Squelch",
    "Width",
    "Power",
    "Tone mode",
    "TX tone",
    "RX tone",
#ifdef CONFIG_FAST_COPY
    "Tone scan",
#endif
#ifdef CONFIG_DTMF
    "# in TX",
#endif
#ifdef CONFIG_TETRA_CALLREC
    "Save calls",
#endif
};

#ifdef CONFIG_DMR_RX
const char *const settings_dmr_items[] =
{
    "RX timeslot",
    "RX colour code",
#ifdef CONFIG_DMR_TX
    "TX colour code",
    "TX timeslot",
    "Talkgroup",
    "Radio ID",
    "Power",
#endif
#ifdef CONFIG_TETRA_CALLREC
    "Save calls",
#endif
};
#endif

#ifdef CONFIG_NXDN_RX
const char *const settings_nxdn_items[] =
{
    "Rate",
    "RAN",
    "Follow calls",
    "Encrypted",
#ifdef CONFIG_NXDN_TX
    "TX RAN",
    "Talkgroup",
    "Unit ID",
    "Power",
#endif
#ifdef CONFIG_TETRA_CALLREC
    "Save calls",
#endif
};
#endif

#ifdef CONFIG_DPMR
const char *const settings_dpmr_items[] =
{
    "Channel code",
#ifdef CONFIG_DPMR_TX
    "TX code",
    "Called ID",
    "Own ID",
    "Power",
#endif
};
const uint8_t settings_dpmr_num = sizeof(settings_dpmr_items) / sizeof(settings_dpmr_items[0]);
#endif

#ifdef CONFIG_P25_RX
const char *const settings_p25_items[] =
{
    "Follow calls",
    "Encrypted",
    "Talkgroups",
#ifdef CONFIG_P25_TX
    "Talkgroup",
    "Radio ID",
    "Power",
#endif
#ifdef CONFIG_TETRA_CALLREC
    "Save calls",
#endif
};
#endif

#ifdef CONFIG_TETRA
const char *const settings_tetra_items[] =
{
    "Follow calls",
    "Late join",
    "Cell tracking",
    "Alarm beep",
    "Keep filter",
    "Last call",
#ifdef CONFIG_TETRA_CALLREC
    "Save calls",
#endif
#ifdef CONFIG_TETRA_AFC
    "Freq. correct",
#endif
    "Show freq",
    "Auto find",
    "Find span",
    "Cell country",
    "Cell network",
    "Cell LA",
};
#endif

const char *const settings_accessibility_items[] =
{
    "Macro Latch",
    "Voice",
    "Phonetic"
};

const char *const backup_restore_items[] =
{
    "Backup",
    "Restore"
};

#ifdef CONFIG_CHLIST_EDIT
/* Menu > Programming (enum programItems) */
const char *const programming_items[] =
{
    "Channels",
    "Zones",
    "Contacts"
};
#endif

#ifdef UI_TOOLS
/* Menu > Tools (enum toolsItems) */
const char *const tools_items[TL_NUM] =
{
#ifdef CONFIG_FAST_COPY
    "FM fast copy",
#ifdef CONFIG_DMR_RX
    "DMR fast copy",
#endif
#ifdef CONFIG_NXDN_RX
    "NXDN fast copy",
#endif
#ifdef CONFIG_P25_RX
    "P25 fast copy",
#endif
#ifdef CONFIG_FAST_COPY_ALL
    "D-STAR fast copy",
    "YSF fast copy",
    "dPMR fast copy",
#endif
    "FM tone scan",
#endif
#ifdef CONFIG_SCAN
    "Scan",
#endif
#ifdef CONFIG_FOX_HUNT
    "Fox hunt",
#endif
#ifdef CONFIG_SPECTRUM
    "Spectrum",
#endif
#ifdef CONFIG_NEARBY
    "Nearby",
#endif
#ifdef CONFIG_TETRA
    "TETRA finder",
    "TETRA test",
#endif
#ifdef CONFIG_SELFTEST
    "Self test",
#endif
#if defined(CONFIG_VOX) && defined(CONFIG_MIC_TEST)
    "Mic test",
#endif
};
#endif

const char *const info_items[] =
{
    "Version",
    "Bat. Voltage",
    "Bat. Charge",
    "RSSI",
    "Used heap",
    "Band",
    "VHF",
    "UHF",
#if !defined(PLATFORM_C62) && !defined(PLATFORM_RT950)
    "Hw Version", /* These have no revision to read */
#endif
#ifdef PLATFORM_TTWRPLUS
    "Radio",
    "Radio FW",
#endif
};

const char *const authors[] =
{
#if defined(CONFIG_TETRA) || defined(PLATFORM_RT950)
    "Super" CONFIG_SPLASH_NUMBER " by:",
    "Jackson Zhou",
    "jkzhou.ca",
    "C62 & TETRA:",
    "SP5WWP",
    "OpenRTX by:",
#endif
    "Niccolo' IU2KIN",
    "Silvano IU2KWO",
    "Federico IU2NUO",
    "Fred IU2NRO",
    "Joseph VK7JS",
    "Morgan ON4MOD",
    "Marco DM4RCO"
};

static const char *symbols_ITU_T_E161[] =
{
    " 0",
    ",.?1",
    "abc2ABC",
    "def3DEF",
    "ghi4GHI",
    "jkl5JKL",
    "mno6MNO",
    "pqrs7PQRS",
    "tuv8TUV",
    "wxyz9WXYZ",
    "-/*",
    "#"
};

static const char *symbols_ITU_T_E161_callsign[] =
{
    "0 ",
    "1",
    "ABC2",
    "DEF3",
    "GHI4",
    "JKL5",
    "MNO6",
    "PQRS7",
    "TUV8",
    "WXYZ9",
    "-/",
    ""
};

// Calculate number of menu entries
const uint8_t menu_num = sizeof(menu_items)/sizeof(menu_items[0]);
/* Rows of the Settings menu: Accessibility is not one any more */
const uint8_t settings_num = sizeof(settings_items)/sizeof(settings_items[0]) - 1;

/*
 * The Settings menu as shown: the groups, then the modes' pages, the one of
 * the mode in use first, then the rest
 */
static const uint8_t settingsFrontItems[] = { S_RADIO, S_DISPLAY, S_SOUND,
                                              S_KEYS, S_TRANSMIT,
#ifdef CONFIG_SCAN
                                              S_SCAN,
#endif
                                            };
static const uint8_t settingsModeItems[] = { S_FM,
#ifdef CONFIG_M17
                                             S_M17,
#endif
#ifdef CONFIG_TETRA
                                             S_TETRA,
#endif
#ifdef CONFIG_DMR_RX
                                             S_DMR,
#endif
#ifdef CONFIG_NXDN_RX
                                             S_NXDN,
#endif
#ifdef CONFIG_P25_RX
                                             S_P25,
#endif
#ifdef CONFIG_DPMR
                                             S_DPMR,
#endif
                                           };
static const uint8_t settingsModeOf[] = { OPMODE_FM,
#ifdef CONFIG_M17
                                          OPMODE_M17,
#endif
#ifdef CONFIG_TETRA
                                          OPMODE_TETRA,
#endif
#ifdef CONFIG_DMR_RX
                                          OPMODE_DMR,
#endif
#ifdef CONFIG_NXDN_RX
                                          OPMODE_NXDN,
#endif
#ifdef CONFIG_P25_RX
                                          OPMODE_P25,
#endif
#ifdef CONFIG_DPMR
                                          OPMODE_DPMR,
#endif
                                        };
static const uint8_t settingsOtherItems[] = {
#ifdef CONFIG_RTC
                                              S_TIMEDATE,
#endif
#ifdef CONFIG_GPS
                                              S_GPS,
#endif
#ifdef CONFIG_EXTRA_RAM
                                              S_EXTRA_RAM,
#endif
                                              S_RESET2DEFAULTS };

uint8_t _ui_settingsItemAt(uint8_t row, uint8_t mode)
{
    const uint8_t nFront = sizeof(settingsFrontItems);
    if(row < nFront)
        return settingsFrontItems[row];
    row -= nFront;
    const uint8_t nModes = sizeof(settingsModeItems);
    if(row >= nModes)
    {
        row -= nModes;
        return (row < sizeof(settingsOtherItems)) ? settingsOtherItems[row]
                                                  : S_RESET2DEFAULTS;
    }
    uint8_t first = 0;
    while((first < nModes) && (settingsModeOf[first] != mode))
        first++;
    if(first == nModes)
        return settingsModeItems[row];
    if(row == 0)
        return settingsModeItems[first];
    row--;
    if(row >= first)
        row++;
    return settingsModeItems[row];
}
const uint8_t display_num = sizeof(display_items)/sizeof(display_items[0]);
#ifdef CONFIG_GPS
const uint8_t settings_gps_num = sizeof(settings_gps_items)/sizeof(settings_gps_items[0]);
#endif
const uint8_t settings_radio_num = sizeof(settings_radio_items)/sizeof(settings_radio_items[0]);

/* The group of Settings shown on the Settings > Radio screen */
uint8_t _ui_radioGroup = RG_GENERAL;

static const uint8_t rgGeneral[] = {
    R_CALLSIGN,
#ifdef CONFIG_DV_TX
    R_DSTAR_RPT, R_DSTAR_UR,
#endif
    R_BOOT_MSG, R_STEP, R_KEEP_FREQ, R_LOW_BAT,
#ifdef CONFIG_M17
    R_MODE_M17,
#endif
#ifdef CONFIG_TETRA
    R_MODE_TETRA,
#endif
#ifdef CONFIG_DMR_RX
    R_MODE_DMR,
#endif
#ifdef CONFIG_NXDN_RX
    R_MODE_NXDN,
#endif
#ifdef CONFIG_P25_RX
    R_MODE_P25,
#endif
#ifdef CONFIG_DSTAR
    R_MODE_DSTAR,
#endif
#ifdef CONFIG_YSF
    R_MODE_YSF,
#endif
#ifdef CONFIG_DPMR
    R_MODE_DPMR,
#endif
};
static const uint8_t rgSound[] = {
#ifdef CONFIG_SPK_BOOST
    R_SPK_BOOST,
#endif
#ifdef CONFIG_STARTUP_SOUND
    R_BOOT_SOUND,
#endif
    R_KEY_BEEP,
#ifdef CONFIG_ROGER_BEEP
    R_TALK_PERMIT, R_ROGER_BEEP,
#endif
#ifdef CONFIG_FM_SCRAMBLER
    R_FM_SCRAMBLER,
#endif
#ifdef CONFIG_FM_VSC
    R_FM_VSC,
#endif
#ifdef CONFIG_MORSE_ID
    R_MORSE_ID,
#endif
#ifndef CONFIG_NO_VOICE /* Key beep, above, is what is left without it */
    R_VOICE, R_PHONETIC,
#endif
};
static const uint8_t rgKeys[] = {
    R_KEY_MAP,
#if defined(CONFIG_P1_KEY) && defined(CONFIG_PROG_KEYS)
    R_P1_KEY, R_P1_LONG,
#endif
#ifdef CONFIG_PROG_KEYS
    R_P2_KEY, R_P2_LONG, R_RED_SHORT, R_RED_LONG,
#endif
    R_MACRO_LATCH, R_AUTO_LOCK,
};
static const uint8_t rgTransmit[] = {
#ifdef CONFIG_NO_TX
    /* Those of transmitting itself are greyed out (ui_tall.c) */
    R_OFFSET, R_DIRECTION,
#else
    R_TX_OFF, R_OFFSET, R_DIRECTION, R_MIC_GAIN,
#endif
#ifdef CONFIG_ROGER_BEEP
    R_TALK_PERMIT, R_ROGER_BEEP,
#endif
#ifdef CONFIG_VOX
    R_VOX, R_VOX_DELAY,
#endif
#ifndef CONFIG_NO_TX
    R_TX_TIMEOUT, R_BUSY_LOCKOUT,
#endif
};
#ifdef CONFIG_SCAN
static const uint8_t rgScan[] = {
    R_SCAN_RESUME, R_SCAN_MODES, R_SCAN_LO, R_SCAN_HI, R_SCAN_STEP, R_DW,
    R_DW_FREQ,
#ifdef CONFIG_TRIPLE_WATCH
    R_TW_FREQ,
#endif
    R_SCAN_SKIPPED,
};
#endif

static const struct {
    const char *title;
    const uint8_t *items;
    uint8_t count;
} radioGroups[RG_COUNT] = {
    { "General", rgGeneral, sizeof(rgGeneral) },
    { "Sound", rgSound, sizeof(rgSound) },
    { "Custom Keys", rgKeys, sizeof(rgKeys) },
    { "Transmit", rgTransmit, sizeof(rgTransmit) },
#ifdef CONFIG_SCAN
    { "Scan", rgScan, sizeof(rgScan) },
#endif
};

const char *_ui_radioGroupTitle(void)
{
    return radioGroups[_ui_radioGroup % RG_COUNT].title;
}

uint8_t _ui_radioItemAt(uint8_t screen, uint8_t row)
{
    (void)screen;
    uint8_t g = _ui_radioGroup % RG_COUNT;
    if(row >= radioGroups[g].count)
        row = radioGroups[g].count - 1;
    return radioGroups[g].items[row];
}

bool _ui_radioItemIsText(uint8_t item)
{
#ifdef CONFIG_DV_TX
    if (item == R_DSTAR_RPT || item == R_DSTAR_UR)
        return true;
#endif
    return item == R_BOOT_MSG;
}

uint8_t _ui_radioItemMode(uint8_t item)
{
    switch(item)
    {
#ifdef CONFIG_M17
        case R_MODE_M17:
            return OPMODE_M17;
#endif
#ifdef CONFIG_TETRA
        case R_MODE_TETRA:
            return OPMODE_TETRA;
#endif
#ifdef CONFIG_DMR_RX
        case R_MODE_DMR:
            return OPMODE_DMR;
#endif
#ifdef CONFIG_NXDN_RX
        case R_MODE_NXDN:
            return OPMODE_NXDN;
#endif
#ifdef CONFIG_P25_RX
        case R_MODE_P25:
            return OPMODE_P25;
#endif
#ifdef CONFIG_DSTAR
        case R_MODE_DSTAR:
            return OPMODE_DSTAR;
#endif
#ifdef CONFIG_YSF
        case R_MODE_YSF:
            return OPMODE_YSF;
#endif
#ifdef CONFIG_DPMR
        case R_MODE_DPMR:
            return OPMODE_DPMR;
#endif
        default:
            return OPMODE_NONE;
    }
}

bool _ui_modeOn(uint8_t mode)
{
    if(mode == OPMODE_FM)
        return true;
#ifdef CONFIG_EXTRA_RAM
    if(rtx_needsExtraRam(mode) && !platform_extraRam())
        return false;
#endif
    return !settings_modeOff(&state.settings, mode);
}

uint8_t _ui_radioRows(uint8_t screen)
{
    (void)screen;
    return radioGroups[_ui_radioGroup % RG_COUNT].count;
}
#ifdef CONFIG_M17
const uint8_t settings_m17_num = sizeof(settings_m17_items)/sizeof(settings_m17_items[0]);
#endif
const uint8_t settings_fm_num = sizeof(settings_fm_items) / sizeof(settings_fm_items[0]);
#ifdef CONFIG_MEMCH
const char *const settings_memory_items[] =
{
    "Edit",
    "Go to channel",
    "Save current here",
    "Delete"
};
const uint8_t settings_memory_num = sizeof(settings_memory_items) / sizeof(settings_memory_items[0]);
#endif
#ifdef CONFIG_DMR_RX
const uint8_t settings_dmr_num = sizeof(settings_dmr_items) / sizeof(settings_dmr_items[0]);
#endif
#ifdef CONFIG_NXDN_RX
const uint8_t settings_nxdn_num = sizeof(settings_nxdn_items) / sizeof(settings_nxdn_items[0]);
#endif
#ifdef CONFIG_P25_RX
const uint8_t settings_p25_num = sizeof(settings_p25_items) / sizeof(settings_p25_items[0]);
#endif
const uint8_t settings_accessibility_num = sizeof(settings_accessibility_items)/sizeof(settings_accessibility_items[0]);
#ifdef CONFIG_TETRA
const uint8_t settings_tetra_num = sizeof(settings_tetra_items)/sizeof(settings_tetra_items[0]);
#endif
const uint8_t backup_restore_num = sizeof(backup_restore_items)/sizeof(backup_restore_items[0]);
#ifdef CONFIG_CHLIST_EDIT
const uint8_t programming_num = sizeof(programming_items)/sizeof(programming_items[0]);
#endif
const uint8_t info_num = sizeof(info_items)/sizeof(info_items[0]);
const uint8_t author_num = sizeof(authors)/sizeof(authors[0]);

const color_t color_black = {0, 0, 0, 255};
const color_t color_grey = {60, 60, 60, 255};
const color_t color_white = {255, 255, 255, 255};
const color_t yellow_fab413 = {250, 180, 19, 255};

layout_t layout;
state_t last_state;
bool macro_latched;
static ui_state_t ui_state;
#ifdef CONFIG_SCAN
static bool _ui_dwVfoOther(void);

/** The frequency of side B (1) or C (2) of Dual-Watch */
static void _ui_dwSetFreq(uint8_t side, uint32_t hz)
{
    if (side == 1)
        state.settings.dwFreq = hz;
    else if (side == 2)
        state.settings.twFreq = hz;
#ifdef CONFIG_SIDES
    if (side != 0)
        state.settings.sideChannel[side - 1] = 0; /* Not on a channel */
#endif
}

static void _ui_dwDefaultFreq(void);
#endif
static bool macro_menu = false;
static bool layout_ready = false;
static bool redraw_needed = true;

static bool standby = false;
static bool dimmed = false;
static long long last_event_tick = 0;

// UI event queue
static uint8_t evQueue_rdPos;
static uint8_t evQueue_wrPos;
static event_t evQueue[MAX_NUM_EVENTS];


static void _ui_calculateLayout(layout_t *layout)
{
    // Horizontal line height
    static const uint16_t hline_h = 1;
    // Compensate for fonts printing below the start position
    static const uint16_t text_v_offset = 1;

    // Calculate UI layout depending on vertical resolution
    // Tytera MD380, MD-UV380
    #if CONFIG_SCREEN_HEIGHT > 127

    // Height and padding shown in diagram at beginning of file
    static const uint16_t top_h = 16;
    #ifdef CONFIG_UI_STATUS_BAR
    // The meter went to the status bar: the lines a little lower, nearer
    // the middle of the room left above the soft key footer
    static const uint16_t top_pad = 8;
    #else
    static const uint16_t top_pad = 4;
    #endif
    static const uint16_t line1_h = 20;
    static const uint16_t line2_h = 20;
    static const uint16_t line3_h = 20;
    static const uint16_t line3_large_h = 40;
    static const uint16_t line4_h = 20;
    static const uint16_t menu_h = 16;
    static const uint16_t bottom_h = 23;
    static const uint16_t bottom_pad = top_pad;
    static const uint16_t status_v_pad = 2;
    static const uint16_t small_line_v_pad = 2;
    static const uint16_t big_line_v_pad = 6;
    static const uint16_t horizontal_pad = 4;

    // Top bar font: 8 pt
    static const fontSize_t   top_font = FONT_SIZE_8PT;
    static const symbolSize_t top_symbol_size = SYMBOLS_SIZE_8PT;
    // Text line font: 8 pt
    static const fontSize_t line1_font = FONT_SIZE_8PT;
    static const symbolSize_t line1_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t line2_font = FONT_SIZE_8PT;
    static const symbolSize_t line2_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t line3_font = FONT_SIZE_8PT;
    static const symbolSize_t line3_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t line4_font = FONT_SIZE_8PT;
    static const symbolSize_t line4_symbol_size = SYMBOLS_SIZE_8PT;
    // Message font
    const fontSize_t message_font = FONT_SIZE_6PT;
    // Frequency line font: 16 pt
    static const fontSize_t line3_large_font = FONT_SIZE_16PT;
    // Bottom bar font: 8 pt
    static const fontSize_t bottom_font = FONT_SIZE_8PT;
    // TimeDate/Frequency input font
    static const fontSize_t input_font = FONT_SIZE_12PT;
    // Menu font
    static const fontSize_t menu_font = FONT_SIZE_8PT;

    // Radioddity GD-77
    #elif CONFIG_SCREEN_HEIGHT > 63

    // Height and padding shown in diagram at beginning of file
    static const uint16_t top_h = 11;
    static const uint16_t top_pad = 1;
    static const uint16_t line1_h = 10;
    static const uint16_t line2_h = 10;
    static const uint16_t line3_h = 10;
    static const uint16_t line3_large_h = 16;
    static const uint16_t line4_h = 10;
    static const uint16_t menu_h = 10;
    static const uint16_t bottom_h = 15;
    static const uint16_t bottom_pad = 0;
    static const uint16_t status_v_pad = 1;
    static const uint16_t small_line_v_pad = 1;
    static const uint16_t big_line_v_pad = 0;
    static const uint16_t horizontal_pad = 4;

    // Top bar font: 6 pt
    static const fontSize_t   top_font = FONT_SIZE_6PT;
    static const symbolSize_t top_symbol_size = SYMBOLS_SIZE_6PT;
    // Middle line fonts: 5, 8, 8 pt
    static const fontSize_t line1_font = FONT_SIZE_6PT;
    static const symbolSize_t line1_symbol_size = SYMBOLS_SIZE_6PT;
    static const fontSize_t line2_font = FONT_SIZE_6PT;
    static const symbolSize_t line2_symbol_size = SYMBOLS_SIZE_6PT;
    static const fontSize_t line3_font = FONT_SIZE_6PT;
    static const symbolSize_t line3_symbol_size = SYMBOLS_SIZE_6PT;
    static const fontSize_t line3_large_font = FONT_SIZE_10PT;
    static const fontSize_t line4_font = FONT_SIZE_6PT;
    static const symbolSize_t line4_symbol_size = SYMBOLS_SIZE_6PT;
    // Message font
    const fontSize_t message_font = FONT_SIZE_6PT;
    // Bottom bar font: 6 pt
    static const fontSize_t bottom_font = FONT_SIZE_6PT;
    // TimeDate/Frequency input font
    static const fontSize_t input_font = FONT_SIZE_8PT;
    // Menu font
    static const fontSize_t menu_font = FONT_SIZE_6PT;

    // Radioddity RD-5R
    #elif CONFIG_SCREEN_HEIGHT > 47

    // Height and padding shown in diagram at beginning of file
    static const uint16_t top_h = 11;
    static const uint16_t top_pad = 1;
    static const uint16_t line1_h = 0;
    static const uint16_t line2_h = 10;
    static const uint16_t line3_h = 10;
    static const uint16_t line3_large_h = 18;
    static const uint16_t line4_h = 10;
    static const uint16_t menu_h = 10;
    static const uint16_t bottom_h = 0;
    static const uint16_t bottom_pad = 0;
    static const uint16_t status_v_pad = 1;
    static const uint16_t small_line_v_pad = 1;
    static const uint16_t big_line_v_pad = 0;
    static const uint16_t horizontal_pad = 4;

    // Top bar font: 6 pt
    static const fontSize_t   top_font = FONT_SIZE_6PT;
    static const symbolSize_t top_symbol_size = SYMBOLS_SIZE_6PT;
    // Middle line fonts: 16, 16
    static const fontSize_t line2_font = FONT_SIZE_6PT;
    static const fontSize_t line3_font = FONT_SIZE_6PT;
    static const fontSize_t line4_font = FONT_SIZE_6PT;
    static const fontSize_t line3_large_font = FONT_SIZE_12PT;
    // TimeDate/Frequency input font
    static const fontSize_t input_font = FONT_SIZE_8PT;
    // Menu font
    static const fontSize_t menu_font = FONT_SIZE_6PT;
    // Message font
    const fontSize_t message_font = FONT_SIZE_6PT;
    // Not present on this resolution
    static const fontSize_t line1_font = 0;
    static const fontSize_t bottom_font = 0;

    #else
    #error Unsupported vertical resolution!
    #endif

    // Calculate printing positions
    static const uint16_t top_pos   = top_h - status_v_pad - text_v_offset;
    static const uint16_t line1_pos = top_h + top_pad + line1_h - small_line_v_pad - text_v_offset;
    static const uint16_t line2_pos = top_h + top_pad + line1_h + line2_h - small_line_v_pad - text_v_offset;
    static const uint16_t line3_pos = top_h + top_pad + line1_h + line2_h + line3_h - small_line_v_pad - text_v_offset;
    static const uint16_t line4_pos = top_h + top_pad + line1_h + line2_h + line3_h + line4_h - small_line_v_pad - text_v_offset;
    static const uint16_t line3_large_pos = top_h + top_pad + line1_h + line2_h + line3_large_h - big_line_v_pad - text_v_offset;
    static const uint16_t bottom_pos = CONFIG_SCREEN_HEIGHT - bottom_pad - status_v_pad - text_v_offset;

    layout_t new_layout =
    {
        hline_h,
        top_h,
        line1_h,
        line2_h,
        line3_h,
        line3_large_h,
        line4_h,
        menu_h,
        bottom_h,
        bottom_pad,
        status_v_pad,
        horizontal_pad,
        text_v_offset,
        {horizontal_pad, top_pos},
        {horizontal_pad, line1_pos},
        {horizontal_pad, line2_pos},
        {horizontal_pad, line3_pos},
        {horizontal_pad, line3_large_pos},
        {horizontal_pad, line4_pos},
        {horizontal_pad, bottom_pos},
        top_font,
        top_symbol_size,
        line1_font,
        line1_symbol_size,
        line2_font,
        line2_symbol_size,
        line3_font,
        line3_symbol_size,
        line3_large_font,
        line4_font,
        line4_symbol_size,
        bottom_font,
        input_font,
        menu_font,
        message_font
    };

    memcpy(layout, &new_layout, sizeof(layout_t));
}

static void _ui_drawLowBatteryScreen()
{
    gfx_clearScreen();
    uint16_t bat_width = CONFIG_SCREEN_WIDTH / 2;
    uint16_t bat_height = CONFIG_SCREEN_HEIGHT / 3;
    point_t bat_pos = {CONFIG_SCREEN_WIDTH / 4, CONFIG_SCREEN_HEIGHT / 8};
    gfx_drawBattery(bat_pos, bat_width, bat_height, 10);
    point_t text_pos_1 = {0, CONFIG_SCREEN_HEIGHT * 2 / 3};
    point_t text_pos_2 = {0, CONFIG_SCREEN_HEIGHT * 2 / 3 + 16};

    gfx_print(text_pos_1,
              FONT_SIZE_6PT,
              TEXT_ALIGN_CENTER,
              color_white,
              currentLanguage->forEmergencyUse);
    gfx_print(text_pos_2,
              FONT_SIZE_6PT,
              TEXT_ALIGN_CENTER,
              color_white,
              currentLanguage->pressAnyButton);
}

static freq_t _ui_freq_add_digit(freq_t freq, uint8_t pos, uint8_t number)
{
    /* Digit 1 is the 100 MHz one, whatever FREQ_DIGITS */
    freq_t coefficient = 100000000;
    for(uint8_t i = 1; i < pos; i++)
        coefficient /= 10;
    return freq += number * coefficient;
}

/** FM's width, in turn: 12.5 kHz, 25 kHz, AM (receive only, 25 kHz) */
static void _ui_fmWidthNext(channel_t *ch)
{
    if (ch->am) {
        ch->am = 0;
        ch->bandwidth = BW_12_5;
    } else if (ch->bandwidth == BW_12_5) {
        ch->bandwidth = BW_25;
    } else {
        ch->am = 1;
    }
}

#ifdef CONFIG_RTC
static void _ui_timedate_add_digit(datetime_t *timedate, uint8_t pos,
                                   uint8_t number)
{
    vp_flush();
    vp_queueInteger(number);
    if (pos == 2 || pos == 4)
        vp_queuePrompt(PROMPT_SLASH);
    // just indicates separation of date and time.
    if (pos==6) // start of time.
        vp_queueString("hh:mm", vpAnnounceCommonSymbols|vpAnnounceLessCommonSymbols);
    if (pos == 8)
        vp_queuePrompt(PROMPT_COLON);
    vp_play();

    switch(pos)
    {
        // Set date
        case 1:
            timedate->date += number * 10;
            break;
        case 2:
            timedate->date += number;
            break;
        // Set month
        case 3:
            timedate->month += number * 10;
            break;
        case 4:
            timedate->month += number;
            break;
        // Set year
        case 5:
            timedate->year += number * 10;
            break;
        case 6:
            timedate->year += number;
            break;
        // Set hour
        case 7:
            timedate->hour += number * 10;
            break;
        case 8:
            timedate->hour += number;
            break;
        // Set minute
        case 9:
            timedate->minute += number * 10;
            break;
        case 10:
            timedate->minute += number;
            break;
    }
}
#endif

static bool _ui_freq_check_limits(freq_t freq)
{
    bool valid = false;
    const hwInfo_t* hwinfo = platform_getHwInfo();
    if(hwinfo->vhf_band)
    {
        // hwInfo_t frequencies are in MHz
        if(freq >= (hwinfo->vhf_minFreq * 1000000) &&
           freq <= (hwinfo->vhf_maxFreq * 1000000))
        valid = true;
    }
    if(hwinfo->uhf_band)
    {
        // hwInfo_t frequencies are in MHz
        if(freq >= (hwinfo->uhf_minFreq * 1000000) &&
           freq <= (hwinfo->uhf_maxFreq * 1000000))
        valid = true;
    }
#ifdef RX_WIDE_MIN_HZ
    /* Receive anywhere the chip tunes; transmit only in the rated bands
     * (txBand_rated) */
    if(freq >= RX_WIDE_MIN_HZ && freq <= RX_WIDE_MAX_HZ)
        valid = true;
#endif
#ifdef CONFIG_RX_EXTRA_MIN_HZ
    /* Receive tests outside the bands (the radio driver does not transmit
     * there) */
    if(freq >= CONFIG_RX_EXTRA_MIN_HZ && freq <= CONFIG_RX_EXTRA_MAX_HZ)
        valid = true;
#endif
    return valid;
}

#ifdef CONFIG_SCAN
/**
 * The band a frequency is in: its limits in Hz.
 *
 * @return false if it is in none.
 */
static bool _ui_bandOf(freq_t f, freq_t *lo, freq_t *hi)
{
    const hwInfo_t *hw = platform_getHwInfo();
    if(hw->vhf_band && (f >= hw->vhf_minFreq * 1000000u)
       && (f <= hw->vhf_maxFreq * 1000000u))
    {
        *lo = hw->vhf_minFreq * 1000000u;
        *hi = hw->vhf_maxFreq * 1000000u;
        return true;
    }
    if(hw->uhf_band && (f >= hw->uhf_minFreq * 1000000u)
       && (f <= hw->uhf_maxFreq * 1000000u))
    {
        *lo = hw->uhf_minFreq * 1000000u;
        *hi = hw->uhf_maxFreq * 1000000u;
        return true;
    }
#ifdef RX_WIDE_MIN_HZ
    /* Below, between and above them it only receives: a band each */
    if((f >= RX_WIDE_MIN_HZ) && (f <= RX_WIDE_MAX_HZ))
    {
        const freq_t edges[] = { RX_WIDE_MIN_HZ, hw->vhf_minFreq * 1000000u,
                                 hw->vhf_maxFreq * 1000000u,
                                 hw->uhf_minFreq * 1000000u,
                                 hw->uhf_maxFreq * 1000000u, RX_WIDE_MAX_HZ };
        for(uint8_t i = 0; i < 6; i += 2)
        {
            if((f >= edges[i]) && (f <= edges[i + 1]))
            {
                *lo = edges[i];
                *hi = edges[i + 1];
                return true;
            }
        }
    }
#endif
    return false;
}
#endif

static bool _ui_channel_valid(channel_t* channel)
{
return _ui_freq_check_limits(channel->rx_frequency) &&
       _ui_freq_check_limits(channel->tx_frequency);
}

static bool _ui_drawDarkOverlay()
{
    color_t alpha_grey = {0, 0, 0, 255};
    point_t origin = {0, 0};
    gfx_drawRect(origin, CONFIG_SCREEN_WIDTH, CONFIG_SCREEN_HEIGHT, alpha_grey, true);
    return true;
}

#ifdef CONFIG_CHEDITS
/* The memory channel loaded, as loaded, to see it changed */
static int32_t editedIndex = -1;
static channel_t editedChannel;
#endif

/**
 * The number memory mode shows for a channel: its place among the channels
 * of its mode, from 1 (FM channels 20 to 30 of the list are FM 1 to 11).
 * Without memory by mode (no FM screen), its place in the list.
 *
 * @param idx: its index in memory mode (in the bank, if one is active).
 */
static uint16_t _ui_numberInMode(int32_t idx, uint8_t mode)
{
#ifdef CONFIG_UI_FM_SCREEN
    channel_t ch;
    uint16_t n = 0;
    for (int32_t i = 0; i <= idx; i++) {
        int32_t k = state.bank_enabled ? cps_readBankData(state.bank, i) : i;
        if (cps_readChannel(&ch, k) == -1)
            break;
        if (ch.mode == mode)
            n++;
    }
    return n;
#else
    (void) mode;
    return (uint16_t)(idx + 1);
#endif
}

/**
 * The index of a mode's channel from its number (_ui_numberInMode()).
 *
 * @return -1 if the mode has fewer channels.
 */
static int32_t _ui_indexOfNumber(uint16_t number, uint8_t mode)
{
#ifdef CONFIG_UI_FM_SCREEN
    channel_t ch;
    uint16_t n = 0;
    uint16_t count = 4096;
    if (state.bank_enabled) {
        bankHdr_t bank = { 0 };
        cps_readBankHeader(&bank, state.bank);
        count = bank.ch_count;
    }
    for (int32_t i = 0; i < count; i++) {
        int32_t k = state.bank_enabled ? cps_readBankData(state.bank, i) : i;
        if (cps_readChannel(&ch, k) == -1)
            break;
        if ((ch.mode == mode) && (++n == number))
            return i;
    }
    return -1;
#else
    (void) mode;
    return (int32_t)number - 1;
#endif
}

#ifdef CONFIG_MEMCH
/** A saved channel chosen: its codes (struct memchCodes) become the radio's */
static void _ui_memApplyCodes(uint16_t slot, uint8_t mode);
#if defined(CONFIG_CHLIST) && defined(CONFIG_DMR_RX)
static void _ui_dmrApplySettings(void);
#endif
#endif

/*
 * A channel's colour code, timeslot, RAN and talkgroups replace Settings'
 * for as long as it is on. The VFO's own are kept when the first one is
 * applied and come back in VFO mode (_ui_vfoCodesRestore): a memory
 * channel's colour code no longer filters the VFO
 */
static struct {
    bool saved;
#ifdef CONFIG_DMR_RX
    uint8_t dmrColourCode, dmrTxCc, dmrSlotFilter, dmrTxSlot;
    uint32_t dmrTxTg;
#endif
#ifdef CONFIG_NXDN_RX
    uint8_t nxdnRan, nxdnTxRan;
    uint16_t nxdnTxTg;
#endif
#ifdef CONFIG_P25_RX
    uint16_t p25TxTg;
#endif
#ifdef CONFIG_DPMR
    uint8_t dpmrCode, dpmrTxCode;
    uint32_t dpmrTxTo;
#endif
} vfoCodes;

#ifdef CONFIG_DMR_RX
/* What the DMR channel in use brought itself: the rest is Settings > DMR's,
 * and a change to it there is kept */
static struct {
    bool cc, slot, txSlot;
} dmrOwn;

/** Settings > DMR changed on a channel without its own: the VFO's too */
static void _ui_dmrCodesAdopt(void)
{
    if (!dmrOwn.cc) {
        vfoCodes.dmrColourCode = state.settings.dmrColourCode;
        vfoCodes.dmrTxCc = state.settings.dmrTxCc;
    }
    if (!dmrOwn.slot)
        vfoCodes.dmrSlotFilter = state.settings.dmrSlotFilter;
    if (!dmrOwn.txSlot)
        vfoCodes.dmrTxSlot = state.settings.dmrTxSlot;
}
#endif

static void __attribute__((unused)) _ui_vfoCodesSave(void)
{
    if (vfoCodes.saved)
        return;
    vfoCodes.saved = true;
#ifdef CONFIG_DMR_RX
    vfoCodes.dmrColourCode = state.settings.dmrColourCode;
    vfoCodes.dmrTxCc = state.settings.dmrTxCc;
    vfoCodes.dmrSlotFilter = state.settings.dmrSlotFilter;
    vfoCodes.dmrTxSlot = state.settings.dmrTxSlot;
    vfoCodes.dmrTxTg = state.settings.dmrTxTg;
#endif
#ifdef CONFIG_NXDN_RX
    vfoCodes.nxdnRan = state.settings.nxdnRan;
    vfoCodes.nxdnTxRan = state.settings.nxdnTxRan;
    vfoCodes.nxdnTxTg = state.settings.nxdnTxTg;
#endif
#ifdef CONFIG_P25_RX
    vfoCodes.p25TxTg = state.settings.p25TxTg;
#endif
#ifdef CONFIG_DPMR
    vfoCodes.dpmrCode = state.settings.dpmrCode;
    vfoCodes.dpmrTxCode = state.settings.dpmrTxCode;
    vfoCodes.dpmrTxTo = state.settings.dpmrTxTo;
#endif
}

#ifdef CONFIG_DPMR
static void _ui_dpmrApplySettings(void)
{
    dpmrStatus_setCode(state.settings.dpmrCode);
}

/** * and side key + 1 in R mode: any channel code, or only the one of the
 * call shown or last heard */
static void _ui_dpmrToggleCode(void)
{
    struct dpmrStatus ds;

    if(state.settings.dpmrCode != 0)
    {
        state.settings.dpmrCode = 0;
    }
    else
    {
        dpmr_getStatus(&ds);
        const struct dpmrStatusCall *c = dpmr_shownCall(&ds, getTick());
        if((c == NULL) && (ds.nRecent > 0))
            c = &ds.recent[0];
        if((c != NULL) && c->call.codeKnown)
            state.settings.dpmrCode = (uint8_t)(c->call.code + 1);
    }
    _ui_dpmrApplySettings();
}
#endif

static int _ui_fsm_loadChannel(int16_t channel_index, bool *sync_rtx)
{
    channel_t channel;
    int32_t selected_channel = channel_index;
    // If a bank is active, get index from current bank
    if(state.bank_enabled)
    {
        bankHdr_t bank = { 0 };
        cps_readBankHeader(&bank, state.bank);
        if((channel_index < 0) || (channel_index >= bank.ch_count))
            return -1;
        channel_index = cps_readBankData(state.bank, channel_index);
    }

    int result = cps_readChannel(&channel, channel_index);
    // Read successful and channel is valid
    if((result != -1) && _ui_channel_valid(&channel))
    {
#ifdef CONFIG_CHEDITS
        // What was changed of it in the settings (core/chedits.h)
        chedits_apply((uint16_t)channel_index, &channel);
        editedIndex = channel_index;
        editedChannel = channel;
#endif
        // Set new channel index
        state.channel_index = selected_channel;
        state.channel_number = _ui_numberInMode(selected_channel,
                                                channel.mode);
        // Copy channel read to state
        state.channel = channel;
#ifdef CONFIG_CHLIST
        state.listIndex = ((size_t)channel_index < chlist_channelCount())
                        ? channel_index : -1;
#endif
        *sync_rtx = true;
#if defined(CONFIG_NXDN_RX) && defined(CONFIG_CHLIST)
        // An NXDN channel's rate: the list's here, a saved one's with its
        // codes (_ui_memApplyCodes); the VFO's comes back in VFO mode
        // (_ui_nxdnVfoRate)
        if(channel.mode == OPMODE_NXDN)
        {
            struct chlistChannel nc;
            state.nxdn96 = chlist_channel((size_t)channel_index, &nc)
                        && ((nc.flags & CHLIST_NXDN96) != 0);
        }
#endif
#if defined(CONFIG_MEMCH) && defined(CONFIG_CHLIST)
        if((size_t)channel_index >= chlist_channelCount())
        {
            int slot = memch_nth((uint16_t)(channel_index
                                            - chlist_channelCount()));
            if(slot >= 0)
            {
                _ui_vfoCodesSave();
                #ifdef CONFIG_DMR_RX
                if(channel.mode == OPMODE_DMR)
                {
                    _ui_dmrCodesAdopt();
                    dmrOwn.cc = dmrOwn.slot = dmrOwn.txSlot = true;
                }
                #endif
                _ui_memApplyCodes((uint16_t)slot, channel.mode);
            }
        }
#endif
#if defined(CONFIG_CHLIST) && defined(CONFIG_DMR_RX)
        // A list DMR channel with a colour code (CC(n), kept + 1 in rxTone):
        // received and sent on it, in place of Settings > DMR's. Its
        // timeslot sent (TS(n), 1 or 2 in txTone) likewise.
        if((channel.mode == OPMODE_DMR)
           && ((size_t)channel_index < chlist_channelCount()))
        {
            struct chlistChannel lc;
            if(chlist_channel((size_t)channel_index, &lc))
            {
                uint8_t cc = CHLIST_DMR_CC(lc.rxTone);
                uint8_t rs = CHLIST_DMR_RS(lc.rxTone);
                // What it has not: Settings > DMR's, not the last channel's
                _ui_vfoCodesSave();
                _ui_dmrCodesAdopt();
                state.settings.dmrColourCode = vfoCodes.dmrColourCode;
                state.settings.dmrTxCc = vfoCodes.dmrTxCc;
                state.settings.dmrSlotFilter = vfoCodes.dmrSlotFilter;
                state.settings.dmrTxSlot = vfoCodes.dmrTxSlot;
                dmrOwn.cc = (cc >= 1) && (cc <= 16);
                dmrOwn.slot = (rs != 0);
                dmrOwn.txSlot = (lc.txTone == 1) || (lc.txTone == 2);
                if((cc >= 1) && (cc <= 16))
                {
                    state.settings.dmrColourCode = cc;
                    state.settings.dmrTxCc = cc;
                }
                /* The slot heard: 1, 2 or both (0 in the setting) */
                if(rs != 0)
                    state.settings.dmrSlotFilter = (rs == 3) ? 0 : rs;
                _ui_dmrApplySettings();
                if((lc.txTone == 1) || (lc.txTone == 2))
                    state.settings.dmrTxSlot = (lc.txTone == 2);
            }
        }
#endif
#if defined(CONFIG_CHLIST) && defined(CONFIG_DPMR)
        // A list dPMR channel with a channel code (CC(n), kept + 1 in
        // rxTone): received and sent in place of Settings > dPMR's; with an
        // ID to call: called in place of Settings > dPMR's
        if((channel.mode == OPMODE_DPMR)
           && ((size_t)channel_index < chlist_channelCount()))
        {
            struct chlistChannel lc;
            if(chlist_channel((size_t)channel_index, &lc))
            {
                // Without one: the VFO's, not the last channel's
                _ui_vfoCodesSave();
                state.settings.dpmrCode = vfoCodes.dpmrCode;
                state.settings.dpmrTxCode = vfoCodes.dpmrTxCode;
                state.settings.dpmrTxTo = vfoCodes.dpmrTxTo;
                if((lc.rxTone >= 1) && (lc.rxTone <= 64))
                {
                    state.settings.dpmrCode = lc.rxTone;
                    state.settings.dpmrTxCode = lc.rxTone;
                }
                uint32_t to = chlist_dpmrCalled(lc.toneFlags, lc.spare);
                if(to != 0)
                    state.settings.dpmrTxTo = to;
                _ui_dpmrApplySettings();
            }
        }
#endif
    }

    return result;
}

#ifdef CONFIG_CHEDITS
/**
 * A memory channel changed in the settings (width, power, tones) since it
 * was loaded: kept for the next time (core/chedits.h). A list channel's
 * edits are kept apart, a saved FM channel is saved again.
 */
static void _ui_noteChannelEdit(void)
{
    bool memory = (state.ui_screen == MAIN_MEM)
               || ((ui_state.last_main_state == MAIN_MEM)
                   && (state.ui_screen != MAIN_VFO));
    if(!memory || (editedIndex < 0)
       || (state.channel.rx_frequency != editedChannel.rx_frequency)
       || (state.channel.mode != editedChannel.mode) // Not an edit of it
       || (memcmp(&state.channel, &editedChannel, sizeof(channel_t)) == 0))
        return;

    channel_t base;
#ifdef CONFIG_CHLIST
    if((size_t)editedIndex < chlist_channelCount())
    {
        if(cps_readChannel(&base, editedIndex) != -1)
            chedits_note((uint16_t)editedIndex, &base, &state.channel);
    }
#ifdef CONFIG_MEMCH
    else
    {
        int slot = memch_nth((uint16_t)(editedIndex - chlist_channelCount()));
        if(slot >= 0)
            chedits_noteSaved((uint16_t)slot, &state.channel);
    }
#endif
#endif
    (void)base;
    editedChannel = state.channel;
}
#endif

#ifndef CONFIG_UI_FM_SCREEN
static void _ui_fsm_confirmVFOInput(bool *sync_rtx)
{
    vp_flush();
    // Switch to TX input
    if(ui_state.input_set == SET_RX)
    {
        ui_state.input_set = SET_TX;
        // Reset input position
        ui_state.input_position = 0;
        // announce the rx frequency just confirmed with Enter.
        vp_queueFrequency(ui_state.new_rx_frequency);
        // defer playing till the end.
        // indicate that the user has moved to the tx freq field.
        vp_announceInputReceiveOrTransmit(true, vpqDefault);
    }
    else if(ui_state.input_set == SET_TX)
    {
        // Save new frequency setting
        // If TX frequency was not set, TX = RX
        if(ui_state.new_tx_frequency == 0)
        {
            ui_state.new_tx_frequency = ui_state.new_rx_frequency;
        }
        // Apply new frequencies if they are valid
        if(_ui_freq_check_limits(ui_state.new_rx_frequency) &&
           _ui_freq_check_limits(ui_state.new_tx_frequency))
        {
#ifdef CONFIG_SCAN
            if (_ui_dwVfoOther())
                _ui_dwSetFreq(state.dwSide, ui_state.new_rx_frequency);
            else
#endif
            {
            freq_t from = state.channel.rx_frequency;
            state.channel.rx_frequency = ui_state.new_rx_frequency;
            state.channel.tx_frequency = ui_state.new_tx_frequency;
            airBand_follow(&state.channel, from);
            }
            *sync_rtx = true;
            // force init to clear any prompts in progress.
            // defer play because play is called at the end of the function
            //due to above freq queuing.
            vp_announceFrequencies(state.channel.rx_frequency,
                                   state.channel.tx_frequency, vpqInit);
        }
        else
        {
            vp_announceError(vpqInit);
        }

        state.ui_screen = MAIN_VFO;
    }

    vp_play();
}
#endif

#ifdef CONFIG_TETRA
/* In ui_main.c */
extern void _ui_tetraToggleLine1(void);
extern bool _ui_tetraClosePopup(void);
extern void _ui_drawTetraRecent(ui_state_t *ui_state);
extern void _ui_drawTetraFieldTest(ui_state_t *ui_state);
extern void _ui_drawTetraFinder(ui_state_t *ui_state);
extern void _ui_drawTetraHunt(ui_state_t *ui_state);
extern void _ui_drawTetraHistory(ui_state_t *ui_state);
extern void _ui_drawSettingsTetra(ui_state_t *ui_state);
extern uint32_t _ui_tetraHoldCandidate(void);
extern void _ui_drawTetraRecentDetail(ui_state_t *ui_state);
extern void _ui_drawTetraMessages(ui_state_t *ui_state);
extern void _ui_drawTetraMessage(ui_state_t *ui_state);
extern void _ui_drawTetraActivity(ui_state_t *ui_state);
extern void _ui_drawTetraActivityDetail(ui_state_t *ui_state);
extern bool _ui_tetraCallActive(void);

/**
 * Hand the TETRA settings (Settings > TETRA) to the receiver.
 */
static void _ui_tetraApplySettings(void)
{
    tetraConfig_set(!state.settings.tetraFollowOff,
                    !state.settings.tetraJoinOff,
                    !state.settings.tetraRoamOff,
                    !state.settings.tetraAlarmOff);
    {
        static const unsigned spans[] = { TETRA_HUNT_SPAN_5, TETRA_HUNT_SPAN_2,
                                          TETRA_HUNT_SPAN_10 };
        uint8_t v = state.settings.tetraHuntSpan;
        tetraConfig_setHunt(!state.settings.tetraHuntOff, spans[v < 3 ? v : 0]);
    }
#ifdef CONFIG_TETRA_CALLREC
    tetraCallRec_enable(state.settings.tetraSaveCalls);
    callRec_saveModes(state.settings.saveModes);
#endif
}

#ifdef CONFIG_TETRA_CALLREC
/** Save calls of a mode on or off (each mode's settings page) */
static void _ui_toggleSaveMode(uint8_t mode)
{
    state.settings.saveModes ^= (uint8_t)(1u << mode);
    callRec_saveModes(state.settings.saveModes);
}
#endif

/*
 * T mode in VFO: the talkgroup filter goes to All (a typed frequency is
 * not the network the filters are for); back in memory mode the filter
 * before comes back
 */
static bool tetraVfoFilterSaved;
static size_t tetraVfoFilter;

static void _ui_tetraVfoFilter(void)
{
    if (state.channel.mode != OPMODE_TETRA)
        return;
    if (state.ui_screen == MAIN_VFO && !tetraVfoFilterSaved) {
        tetraVfoFilter = tetraIds_selectedFilter();
        tetraVfoFilterSaved = true;
        if (tetraVfoFilter != 0)
            tetraIds_selectFilter(0);
    } else if (state.ui_screen == MAIN_MEM && tetraVfoFilterSaved) {
        tetraVfoFilterSaved = false;
        if (tetraVfoFilter < tetraIds_filterCount()
            && tetraVfoFilter != tetraIds_selectedFilter())
            tetraIds_selectFilter(tetraVfoFilter);
    }
}

static void _ui_menuBack(uint8_t prev_state);
static void _ui_chEntryCancel(void);
static void _ui_setMode(uint8_t next, bool *sync_rtx,
                        enum vpQueueFlags queueFlags);

#ifdef CONFIG_SCAN
static void _ui_scanStop(void);
#endif

/* Opened from the menu: red goes back there, not to the main screen */
static bool finderFromMenu;

/** Open the TETRA finder, from the menu or by a programmable key */
static void _ui_tetraFinderOpen(bool fromMenu)
{
    finderFromMenu = fromMenu;
    ui_state.menu_selected = 0;
    ui_state.tf_typing = 0;
    ui_state.tf_status = NULL;
    state.ui_screen = TETRA_FINDER;
}

/**
 * To T mode, for a hunt or a cell of the finder's lists: to its own place as
 * a long 5 would go (memory stays memory), the screen shown kept. In a zone,
 * which is locked, to the zone's first TETRA channel.
 *
 * @return NULL, or why it stays in its mode.
 */
static const char *_ui_tetraEnter(bool *sync_rtx)
{
    if(state.channel.mode == OPMODE_TETRA)
        return NULL;
    if(!_ui_modeOn(OPMODE_TETRA))
        return "TETRA mode is off";

    uint8_t screen = state.ui_screen;
    bool memory = (ui_state.last_main_state == MAIN_MEM);
#ifdef CONFIG_CHLIST
    int32_t inZone = -1;
    if(memory && state.bank_enabled)
    {
        bankHdr_t bank = { 0 };
        channel_t ch;
        cps_readBankHeader(&bank, state.bank);
        for(uint16_t j = 0; (j < bank.ch_count) && (inZone < 0); j++)
        {
            int32_t k = cps_readBankData(state.bank, j);
            if((cps_readChannel(&ch, k) != -1) && (ch.mode == OPMODE_TETRA))
                inZone = j;
        }
        if(inZone < 0)
            return "No TETRA in this zone";
    }
#endif
    _ui_chEntryCancel();
#ifdef CONFIG_SCAN
    _ui_scanStop();
#endif
    /* The mode's place depends on the main screen it is changed on */
    state.ui_screen = memory ? MAIN_MEM : MAIN_VFO;
#ifdef CONFIG_CHLIST
    if(inZone >= 0)
        _ui_fsm_loadChannel((int16_t)inZone, sync_rtx);
    else
#endif
        _ui_setMode(OPMODE_TETRA, sync_rtx, vp_getVoiceLevelQueueFlags());
    state.ui_screen = screen;
    return NULL;
}

/**
 * Start a hunt (enum tetraHuntMode), in T mode.
 *
 * @return false if it can't: tf_status says why.
 */
static bool _ui_tetraHuntStart(uint8_t mode, bool *sync_rtx)
{
    uint32_t from = state.settings.tetraHuntLo;
    uint32_t to = state.settings.tetraHuntHi;
    uint32_t lo, hi;

    if(mode == TETRA_HUNT_RANGE && (from != 0 || to != 0)
       && !tetraHunt_range(from, to, 0, tetraConfig_huntSpan(), &lo, &hi))
    {
        ui_state.tf_status = "Too narrow, min 0.1 MHz";
        return false;
    }
    ui_state.tf_status = _ui_tetraEnter(sync_rtx);
    if(ui_state.tf_status != NULL)
        return false;
    tetraStatus_requestHunt(mode, from, to);
    return true;
}

#ifdef RX_WIDE_MAX_HZ
_Static_assert(TETRA_HUNT_RX_MIN_HZ == RX_WIDE_MIN_HZ
               && TETRA_HUNT_RX_MAX_HZ == RX_WIDE_MAX_HZ,
               "The finder's range is what the receiver tunes");
#endif

/** Take the digits typed for a limit: MHz, three before the point; none or
 * all zeros: not set */
static void _ui_tetraRangeTyped(void)
{
    char d[10] = "000000000";
    size_t n = strlen(ui_state.tf_digits);
    memcpy(d, ui_state.tf_digits, (n > 9) ? 9 : n);
    uint32_t hz = (uint32_t)strtoul(d, NULL, 10);

    if(hz != 0 && (hz < TETRA_HUNT_RX_MIN_HZ || hz > TETRA_HUNT_RX_MAX_HZ))
        ui_state.tf_status = "Only 18 to 600 MHz";
    else if(ui_state.tf_typing == TF_FROM)
        state.settings.tetraHuntLo = hz;
    else
        state.settings.tetraHuntHi = hz;
    ui_state.tf_typing = 0;
}

/**
 * The TETRA finder (Menu > TETRA finder, or a programmable key): Up / Down
 * pick a row, green does it, red goes back.
 * - Find nearby cell, Scan range, Scan all bands: start that hunt (one
 *   running is only shown), on the hunt's screen; from another mode, in T
 *   mode.
 * - From, To: the range's limits, typed in MHz: digits (green not needed
 *   first), then green keeps, red leaves it as it was, Up / Down erase.
 * - History: the cells the hunts found.
 * - Auto find: on or off (as Settings > TETRA).
 */
static void _ui_tetraFinderKey(kbd_msg_t msg, bool *sync_rtx)
{
    struct tetraStatus ts;

    if(ui_state.tf_typing != 0)
    {
        size_t len = strlen(ui_state.tf_digits);
        if(msg.keys & KEY_ENTER)
            _ui_tetraRangeTyped();
        else if(msg.keys & KEY_ESC)
            ui_state.tf_typing = 0;
        else if(msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT))
        {
            if(len > 0)
                ui_state.tf_digits[len - 1] = '\0';
        }
        else if(input_isNumberPressed(msg) && !msg.repeat
                && (len < sizeof(ui_state.tf_digits) - 1))
        {
            ui_state.tf_digits[len] = (char)('0' + input_getPressedNumber(msg));
            ui_state.tf_digits[len + 1] = '\0';
        }
        return;
    }

    uint8_t sel = ui_state.menu_selected;
    bool limit = (sel == TF_FROM) || (sel == TF_TO);
    if(msg.keys != 0)
        ui_state.tf_status = NULL;
    if(limit && input_isNumberPressed(msg))
    {
        ui_state.tf_typing = sel;
        ui_state.tf_digits[0] = (char)('0' + input_getPressedNumber(msg));
        ui_state.tf_digits[1] = '\0';
        return;
    }

    tetra_getStatus(&ts);
    uint8_t rows = TETRA_FINDER_ROWS;
    bool hunting = ts.searching && ts.huntPercent <= 100;

    if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
    {
        ui_state.menu_selected = (ui_state.menu_selected > 0)
                               ? ui_state.menu_selected - 1 : rows - 1;
    }
    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
    {
        ui_state.menu_selected = (uint8_t)((ui_state.menu_selected + 1)
                                           % rows);
    }
    else if(msg.keys & KEY_ENTER)
    {
        switch(ui_state.menu_selected)
        {
            case TF_NEARBY:
            case TF_RANGE:
            case TF_ALL:
                /* Starts it, and shows it; one running is only shown (it
                 * is stopped from there) */
                if(!hunting
                   && !_ui_tetraHuntStart((sel == TF_ALL) ? TETRA_HUNT_ANY
                                          : (sel == TF_RANGE)
                                              ? TETRA_HUNT_RANGE
                                              : TETRA_HUNT_AROUND, sync_rtx))
                    break;
                ui_state.menu_selected = 0;
                state.ui_screen = TETRA_HUNT_VIEW;
                break;
            case TF_FROM:
            case TF_TO:
                ui_state.tf_typing = sel;
                ui_state.tf_digits[0] = '\0';
                break;
            case TF_AUTO:
                state.settings.tetraHuntOff = !state.settings.tetraHuntOff;
                _ui_tetraApplySettings();
                break;
            case TF_HISTORY:
                ui_state.menu_selected = 0;
                state.ui_screen = TETRA_HISTORY_VIEW;
                break;
            default:
                break;
        }
    }
    else if(msg.keys & KEY_ESC)
    {
        if(finderFromMenu)
            _ui_menuBack(MENU_TOOLS);
        else
            state.ui_screen = ui_state.last_main_state;
    }
}

/**
 * The finder's History: Up / Down pick a cell, green tunes it (back to the
 * main screen; not while a hunt runs), red goes back to the finder.
 */
static void _ui_tetraHistoryKey(kbd_msg_t msg, bool *sync_rtx)
{
    struct tetraHuntSeen seen[TETRA_HUNT_HISTORY];
    unsigned n = tetraStatus_history(seen);
    struct tetraStatus ts;
    tetra_getStatus(&ts);
    bool hunting = ts.searching && ts.huntPercent <= 100;

    if(msg.keys & KEY_ESC)
    {
        ui_state.menu_selected = TF_HISTORY;
        state.ui_screen = TETRA_FINDER;
        return;
    }
    if(n == 0)
        return;
    if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
    {
        ui_state.menu_selected = (ui_state.menu_selected > 0)
                               ? ui_state.menu_selected - 1
                               : (uint8_t)(n - 1);
    }
    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
    {
        ui_state.menu_selected = (uint8_t)((ui_state.menu_selected + 1) % n);
    }
    else if(msg.keys & KEY_ENTER)
    {
        if(ui_state.menu_selected < n && !hunting)
        {
            /* From another mode: to T mode first */
            ui_state.tf_status = _ui_tetraEnter(sync_rtx);
            if(ui_state.tf_status != NULL)
            {
                ui_state.menu_selected = TF_HISTORY;
                state.ui_screen = TETRA_FINDER;
                return;
            }
            tetraStatus_requestCell(seen[ui_state.menu_selected].freq);
            ui_state.menu_selected = 0;
            state.ui_screen = ui_state.last_main_state;
        }
    }
}

/**
 * The hunt's screen: while it runs green or red stops it (the screen then
 * says Stopped, with what it found so far). Once it ended, Up/Down pick a
 * network found and green tunes it (back to the main screen), or the last
 * row hunts again; red goes back to the finder.
 */
static void _ui_tetraHuntKey(kbd_msg_t msg, bool *sync_rtx)
{
    struct tetraStatus ts;
    tetra_getStatus(&ts);
    bool running = ts.searching && ts.huntPercent <= 100;
    uint8_t rows = (uint8_t)(ts.nNets + 1);

    if(running)
    {
        /* A stop request never starts one (the receiver may end it on its
         * own meanwhile) */
        if(msg.keys & (KEY_ENTER | KEY_ESC))
        {
            ui_state.menu_selected = 0;
            tetraStatus_requestHuntStop();
        }
        return;
    }
    if(msg.keys & KEY_ESC)
    {
        /* Asked for and not begun yet: not wanted any more */
        if(ts.hunt.result == TETRA_STATUS_HUNT_NONE)
            tetraStatus_requestHuntStop();
        ui_state.menu_selected = ts.huntRange ? TF_RANGE
                               : ts.huntAny ? TF_ALL : TF_NEARBY;
        ui_state.tf_status = NULL;
        state.ui_screen = TETRA_FINDER;
        return;
    }
    /* Not begun yet: nothing to pick */
    if(ts.hunt.result == TETRA_STATUS_HUNT_NONE)
        return;
    if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
    {
        ui_state.menu_selected = (ui_state.menu_selected > 0)
                               ? ui_state.menu_selected - 1 : rows - 1;
    }
    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
    {
        ui_state.menu_selected = (uint8_t)((ui_state.menu_selected + 1)
                                           % rows);
    }
    else if(msg.keys & KEY_ENTER)
    {
        if(ui_state.menu_selected < ts.nNets)
        {
            tetraStatus_requestNet(ui_state.menu_selected);
            ui_state.menu_selected = 0;
            state.ui_screen = ui_state.last_main_state;
        }
        else
        {
            uint8_t mode = ts.huntRange ? TETRA_HUNT_RANGE
                         : ts.huntAny ? TETRA_HUNT_ANY : TETRA_HUNT_AROUND;
            ui_state.menu_selected = 0;
            if(!_ui_tetraHuntStart(mode, sync_rtx))
                state.ui_screen = TETRA_FINDER;
        }
    }
}

/**
 * Remember the talkgroup filter for the next power on. A held talkgroup
 * is not kept: the filter before it is. In VFO the memory mode's filter,
 * which comes back there.
 */
static void _ui_tetraRememberFilter(void)
{
    size_t filter = tetraVfoFilterSaved ? tetraVfoFilter
                                        : tetraIds_selectedFilter();

    if (filter < tetraIds_filterCount())
        state.settings.tetraFilter = (uint8_t)filter;
}

/**
 * Change a TETRA setting.
 *
 * @param item: enum settingsTetraItems.
 * @param on: new value.
 */
static void _ui_changeTetraSetting(uint8_t item, bool on)
{
    switch (item) {
        case T_FOLLOW:
            state.settings.tetraFollowOff = !on;
            break;
        case T_JOIN:
            state.settings.tetraJoinOff = !on;
            break;
        case T_ROAM:
            state.settings.tetraRoamOff = !on;
            break;
        case T_ALARM_BEEP:
            state.settings.tetraAlarmOff = !on;
            break;
        case T_KEEP_FILTER:
            state.settings.tetraFilterReset = !on;
            break;
        case T_LAST_CALL:
            state.settings.tetraLastCallOff = !on;
            break;
#ifdef CONFIG_TETRA_CALLREC
        case T_SAVE_CALLS:
            // Off, All, Marked, Filter: up the next, down the one before
            if (on && state.settings.tetraSaveCalls + 1 < CALLREC_MODES)
                state.settings.tetraSaveCalls++;
            else if (!on && state.settings.tetraSaveCalls > 0)
                state.settings.tetraSaveCalls--;
            break;
#endif
#ifdef CONFIG_TETRA_AFC
        case T_AFC:
            state.settings.tetraAfcOff = !on;
            break;
#endif
        case T_SHOW_FREQ:
            state.settings.tetraFreqAlways = on;
            break;
        case T_HUNT:
            state.settings.tetraHuntOff = !on;
            break;
        case T_HUNT_SPAN:
            // +-5, +-2, +-10 MHz: up the next, down the one before
            if (on && state.settings.tetraHuntSpan < 2)
                state.settings.tetraHuntSpan++;
            else if (!on && state.settings.tetraHuntSpan > 0)
                state.settings.tetraHuntSpan--;
            break;
        case T_CELL_NET: {
            // Auto, MNC only, Off: up the next, down the one before
            uint8_t h = state.settings.tetraCellHide;
            uint8_t v = (h & TETRA_CELL_HIDE_NET) ? 2
                      : (h & TETRA_CELL_NET_MNC) ? 1 : 0;
            if (on && v < 2)
                v++;
            else if (!on && v > 0)
                v--;
            h &= (uint8_t)~(TETRA_CELL_HIDE_NET | TETRA_CELL_NET_MNC);
            if (v == 2)
                h |= TETRA_CELL_HIDE_NET;
            else if (v == 1)
                h |= TETRA_CELL_NET_MNC;
            state.settings.tetraCellHide = h;
            break;
        }
        case T_CELL_COUNTRY:
        case T_CELL_LA: {
            // On shows the part: its hide bit clear
            uint8_t bit = (item == T_CELL_LA) ? TETRA_CELL_HIDE_LA
                                              : TETRA_CELL_HIDE_COUNTRY;
            if (on)
                state.settings.tetraCellHide &= (uint8_t)~bit;
            else
                state.settings.tetraCellHide |= bit;
            break;
        }
        default:
            return;
    }
    _ui_tetraApplySettings();
}

/*
 * #, * or 0 pressed: its short action waits for the key to be released, so
 * that holding it for the long action does not do the short one first.
 */
static keyboard_t tetraPendingKey;

/**
 * Short press of # or *: next / previous talkgroup filter, or release a
 * held talkgroup. Of 0: recent calls. Of red: stop the call being heard,
 * or with none, close the notice shown, or with none, search for the best
 * signal.
 */
static void _ui_tetraShortKey(keyboard_t key)
{
    if(key == KEY_ESC)
    {
        struct tetraStatus ts;
        tetra_getStatus(&ts);
        /* A call shown, or its speech still playing out: stop it (its
         * talkgroup stays stopped on the cell a search moves to). Else a
         * notice shown (an SDS, a cell move): close it. Else search for
         * the best signal */
        if(ts.call || tetraSpeech_playing())
            tetraStatus_requestSkip();
        else if(!_ui_tetraClosePopup())
            tetraStatus_requestSearch();
    }
    else if(key == KEY_0)
    {
        ui_state.last_main_state = state.ui_screen;
        ui_state.menu_selected = 0;
        ui_state.calls_from_menu = false;
        _ui_callListMode(OPMODE_TETRA);
        _ui_callForget();
        state.ui_screen = TETRA_RECENT;
    }
    else if(tetraIds_held() != 0)
        tetraIds_release();
    else if(tetraIds_filterCount() > 1)
        tetraIds_stepFilter((key == KEY_HASH) ? 1 : -1);

    _ui_tetraRememberFilter();
}

/**
 * TETRA keys on the main screens:
 * - # / *, on release: next / previous talkgroup filter, or release a held
 *   talkgroup;
 * - long #: hold the current or last heard talkgroup, or release it;
 * - long *: switch line 1 between the last call heard and the signal;
 * - 0, on release: recent calls;
 * - red on release: stop the call being heard (its talkgroup until quiet),
 *   else close the notice shown, else search the known carriers for the
 *   best signal; long 0: that search;
 * - red: the red key's own actions (_ui_redKey), a call or notice first.
 *
 * @return true if the key was used.
 */
static bool _ui_tetraKeys(kbd_msg_t msg)
{
    if(state.channel.mode != OPMODE_TETRA)
    {
        tetraPendingKey = 0;
        return false;
    }

    // # or * released before its long press: do the short action
    if((tetraPendingKey != 0) && ((msg.keys & tetraPendingKey) == 0))
    {
        _ui_tetraShortKey(tetraPendingKey);
        tetraPendingKey = 0;
        if(msg.keys == 0)
            return true;
    }

    if(msg.long_press)
    {
        if(msg.keys & KEY_HASH)
        {
            tetraPendingKey = 0;
            if(tetraIds_held() != 0)
                tetraIds_release();
            else
                tetraIds_hold(_ui_tetraHoldCandidate());
            return true;
        }
        if(msg.keys & KEY_STAR)
        {
            tetraPendingKey = 0;
            _ui_tetraToggleLine1();
            return true;
        }
        if(msg.keys & KEY_0)
        {
            tetraPendingKey = 0;
            tetraStatus_requestSearch();
            return true;
        }
        return false;
    }

    if(msg.keys & KEY_HASH)
        tetraPendingKey = KEY_HASH;
    else if(msg.keys & KEY_STAR)
        tetraPendingKey = KEY_STAR;
    else if(msg.keys & KEY_0)
        tetraPendingKey = KEY_0;
    else
        return false;

    return true;
}
#endif

#ifdef CONFIG_DMR_RX
/* In ui_modes.c and ui_menu.c */
extern void _ui_drawDmrRecent(ui_state_t *ui_state);
extern void _ui_drawSettingsDmr(ui_state_t *ui_state);
extern void _ui_drawSettingsNxdn(ui_state_t *ui_state);
extern void _ui_drawSettingsP25(ui_state_t *ui_state);
extern void _ui_drawSettingsDpmr(ui_state_t *ui_state);

/**
 * Hand the DMR filters (Settings > DMR, # and *) to the receiver.
 */
static void _ui_dmrApplySettings(void)
{
    dmrStatus_setFilter(state.settings.dmrSlotFilter,
                        state.settings.dmrColourCode);
}

#ifdef CONFIG_DMR_TX
static void _ui_changeFmSetting(uint8_t item, int step);

/** An ID or talkgroup one up or down, from 1 to DMR_TX_ID_MAX around */
static uint32_t _ui_stepDmrId(uint32_t id, int step)
{
    if ((step < 0) && (id <= 1))
        return DMR_TX_ID_MAX;
    if ((step > 0) && (id >= DMR_TX_ID_MAX))
        return 1;
    return id + step;
}
#endif

/**
 * Change a DMR setting.
 *
 * @param item: enum settingsDmrItems.
 * @param step: +1 or -1.
 */
static void _ui_changeDmrSetting(uint8_t item, int step)
{
    switch (item) {
#ifdef CONFIG_DMR_TX
        case DMR_TX_CC: {
            uint8_t cc = dmrTx_colourCode(state.settings.dmrTxCc);
            state.settings.dmrTxCc = (uint8_t)(((cc + 16 + step) % 16) + 1);
            return;
        }
        case DMR_TX_SLOT:
            (void)step;
            state.settings.dmrTxSlot = !state.settings.dmrTxSlot;
            return;
        case DMR_TX_TG:
            state.settings.dmrTxTg =
                _ui_stepDmrId(dmrTx_talkgroup(state.settings.dmrTxTg), step);
            return;
        case DMR_TX_ID:
            state.settings.dmrTxId =
                _ui_stepDmrId(dmrTx_radioId(state.settings.dmrTxId), step);
            return;
        case DMR_POWER:
            _ui_changeFmSetting(FM_POWER, step);
            return;
#endif
#ifdef CONFIG_TETRA_CALLREC
        case DMR_SAVE_CALLS:
            _ui_toggleSaveMode(OPMODE_DMR);
            return;
#endif
        case DMR_TIMESLOT:
            state.settings.dmrSlotFilter =
                (uint8_t)((state.settings.dmrSlotFilter + 3 + step) % 3);
            break;
        case DMR_COLOUR_CODE:
            state.settings.dmrColourCode =
                (uint8_t)((state.settings.dmrColourCode + 17 + step) % 17);
            break;
        default:
            return;
    }
    _ui_dmrApplySettings();
}

#ifdef CONFIG_NXDN_RX
static void _ui_nxdnApplySettings(void)
{
    nxdnStatus_setFilter(state.settings.nxdnRan, state.settings.nxdnHideEnc,
                         !state.settings.nxdnNoFollow);
}
#endif /* CONFIG_NXDN_RX */

/**
 * Back in VFO mode: the colour codes, timeslots, RANs and talkgroups the
 * VFO had before a channel's replaced them. Once, when the VFO shows.
 */
static void _ui_vfoCodesRestore(void)
{
    if (!vfoCodes.saved || state.ui_screen != MAIN_VFO)
        return;
    vfoCodes.saved = false;
#ifdef CONFIG_DMR_RX
    _ui_dmrCodesAdopt();
    dmrOwn.cc = dmrOwn.slot = dmrOwn.txSlot = false;
    state.settings.dmrColourCode = vfoCodes.dmrColourCode;
    state.settings.dmrTxCc = vfoCodes.dmrTxCc;
    state.settings.dmrSlotFilter = vfoCodes.dmrSlotFilter;
    state.settings.dmrTxSlot = vfoCodes.dmrTxSlot;
    state.settings.dmrTxTg = vfoCodes.dmrTxTg;
    _ui_dmrApplySettings();
#endif
#ifdef CONFIG_NXDN_RX
    state.settings.nxdnRan = vfoCodes.nxdnRan;
    state.settings.nxdnTxRan = vfoCodes.nxdnTxRan;
    state.settings.nxdnTxTg = vfoCodes.nxdnTxTg;
    _ui_nxdnApplySettings();
#endif
#ifdef CONFIG_P25_RX
    state.settings.p25TxTg = vfoCodes.p25TxTg;
#endif
#ifdef CONFIG_DPMR
    state.settings.dpmrCode = vfoCodes.dpmrCode;
    state.settings.dpmrTxCode = vfoCodes.dpmrTxCode;
    state.settings.dpmrTxTo = vfoCodes.dpmrTxTo;
    _ui_dpmrApplySettings();
#endif
}

#ifdef CONFIG_DPMR
/**
 * Change a dPMR setting.
 *
 * @param item: enum settingsDpmrItems.
 * @param step: +1 or -1.
 */
static void _ui_changeDpmrSetting(uint8_t item, int step)
{
    switch (item) {
        case DPMR_CODE:
            state.settings.dpmrCode =
                (uint8_t)((state.settings.dpmrCode + 65 + step) % 65);
            _ui_dpmrApplySettings();
            break;
#ifdef CONFIG_DPMR_TX
        case DPMR_TX_CODE:
            state.settings.dpmrTxCode =
                (uint8_t)((state.settings.dpmrTxCode + 65 + step) % 65);
            break;
        case DPMR_TX_TO:
            state.settings.dpmrTxTo =
                dpmrTx_stepId(dpmrTx_called(state.settings.dpmrTxTo), step);
            break;
        case DPMR_TX_ID:
            state.settings.dpmrTxId =
                dpmrTx_stepId(dpmrTx_own(state.settings.dpmrTxId), step);
            break;
        case DPMR_POWER:
            _ui_changeFmSetting(FM_POWER, step);
            break;
#endif
        default:
            break;
    }
}
#endif

#ifdef CONFIG_NXDN_RX
/** In VFO mode, NXDN's rate is Settings > NXDN's; a channel has its own */
static void _ui_nxdnVfoRate(bool *sync_rtx)
{
    bool nxdn96 = (state.settings.nxdnRate != 0);
    if((state.ui_screen != MAIN_VFO) || (state.nxdn96 == nxdn96))
        return;
    state.nxdn96 = nxdn96;
    if(state.channel.mode == OPMODE_NXDN)
        *sync_rtx = true;
}

/**
 * Change an NXDN setting.
 *
 * @param item: enum settingsNxdnItems.
 * @param step: +1 or -1.
 */
static void _ui_changeNxdnSetting(uint8_t item, int step)
{
    switch (item) {
        case NXDN_RATE:
            // On a memory channel, until it is chosen again (its own is
            // changed in the channel's form); in VFO mode kept
            state.nxdn96 = !state.nxdn96;
            if(ui_state.last_main_state != MAIN_MEM)
                state.settings.nxdnRate = state.nxdn96 ? 1 : 0;
            return;
        case NXDN_RAN:
            state.settings.nxdnRan =
                (uint8_t)((state.settings.nxdnRan + 65 + step) % 65);
            break;
        case NXDN_FOLLOW:
            state.settings.nxdnNoFollow = !state.settings.nxdnNoFollow;
            break;
        case NXDN_ENCRYPTED:
            state.settings.nxdnHideEnc = !state.settings.nxdnHideEnc;
            break;
#ifdef CONFIG_NXDN_TX
        case NXDN_TX_RAN: {
            uint8_t ran = nxdnTx_ran(state.settings.nxdnTxRan);
            state.settings.nxdnTxRan = (uint8_t)(((ran + 64 + step) % 64) + 1);
            return;
        }
        case NXDN_TX_TG:
            state.settings.nxdnTxTg = (uint16_t)
                (nxdnTx_talkgroup(state.settings.nxdnTxTg) + step);
            if (state.settings.nxdnTxTg == 0)
                state.settings.nxdnTxTg = (step > 0) ? 1 : 65535;
            return;
        case NXDN_TX_ID:
            state.settings.nxdnTxId = (uint16_t)
                (nxdnTx_unitId(state.settings.nxdnTxId) + step);
            if (state.settings.nxdnTxId == 0)
                state.settings.nxdnTxId = (step > 0) ? 1 : 65535;
            return;
        case NXDN_POWER:
            _ui_changeFmSetting(FM_POWER, step);
            return;
#endif
#ifdef CONFIG_TETRA_CALLREC
        case NXDN_SAVE_CALLS:
            _ui_toggleSaveMode(OPMODE_NXDN);
            return;
#endif
        default:
            return;
    }
    _ui_nxdnApplySettings();
}
#endif

#ifdef CONFIG_P25_RX
static void _ui_p25ApplySettings(void)
{
    p25Status_setFilter(state.settings.p25HideEnc, !state.settings.p25NoFollow);
    p25Status_setListedOnly(state.settings.p25Listed);
}

/**
 * Change a P25 setting.
 *
 * @param item: enum settingsP25Items.
 * @param step: +1 or -1.
 */
static void _ui_changeP25Setting(uint8_t item, int step)
{
    (void)step;
    switch(item)
    {
        case P25_FOLLOW:
            state.settings.p25NoFollow = !state.settings.p25NoFollow;
            break;
        case P25_ENCRYPTED:
            state.settings.p25HideEnc = !state.settings.p25HideEnc;
            break;
        case P25_LISTED:
            state.settings.p25Listed = !state.settings.p25Listed;
            break;
#ifdef CONFIG_P25_TX
        case P25_TX_TG:
            state.settings.p25TxTg = (uint16_t)
                (p25Tx_talkgroup(state.settings.p25TxTg) + step);
            if (state.settings.p25TxTg == 0)
                state.settings.p25TxTg = (step > 0) ? 1 : 65535;
            return;
        case P25_TX_ID: {
            uint32_t id = p25Tx_radioId(state.settings.p25TxId);
            if ((step < 0) && (id <= 1))
                id = P25_TX_ID_MAX;
            else if ((step > 0) && (id >= P25_TX_ID_MAX))
                id = 1;
            else
                id += step;
            state.settings.p25TxId = id;
            return;
        }
        case P25_POWER:
            _ui_changeFmSetting(FM_POWER, step);
            return;
#endif
#ifdef CONFIG_TETRA_CALLREC
        case P25_SAVE_CALLS:
            _ui_toggleSaveMode(OPMODE_P25);
            return;
#endif
        default:
            return;
    }
    _ui_p25ApplySettings();
}
#endif

#ifdef UI_CALL_HISTORY
/* In ui_modes.c and ui_menu.c: the call history */
extern int _ui_historyCount(uint8_t mode);
extern const uint8_t callsMenuModes[];

/* The modes with a call history, in the order * and # step through: the
 * order of the modes (callsMenuModes in ui_menu.c is the same) */
static const uint8_t historyModes[] = { OPMODE_FM, OPMODE_M17,
                                         #ifdef CONFIG_TETRA
                                         OPMODE_TETRA,
                                         #endif
                                         OPMODE_DMR,
                                         #ifdef CONFIG_NXDN_RX
                                         OPMODE_NXDN,
                                         #endif
                                         #ifdef CONFIG_P25_RX
                                         OPMODE_P25,
                                         #endif
                                       };
#define HISTORY_MODES (sizeof(historyModes) / sizeof(historyModes[0]))

/**
 * Whether a mode's calls page is shown: its calls are saved (its Save calls
 * setting), or, for TETRA, the radio is in T mode (the calls heard)
 */
bool _ui_historyShown(uint8_t mode)
{
    if (!_ui_modeOn(mode))
        return false;
#ifdef CONFIG_TETRA
    if (mode == OPMODE_TETRA)
        return (state.settings.tetraSaveCalls != 0)
            || (state.channel.mode == OPMODE_TETRA);
#endif
    return (state.settings.saveModes & (1u << mode)) != 0;
}

/**
 * The calls page * (-1) or # (+1) goes to from a mode's, skipping the
 * modes not shown; the mode itself if it is the only one
 */
uint8_t _ui_historyNeighbour(uint8_t mode, int dir)
{
    size_t m = 0;
    while (m < HISTORY_MODES && historyModes[m] != mode)
        m++;
    if (m == HISTORY_MODES)
        m = 0;
    for (size_t i = 1; i <= HISTORY_MODES; i++) {
        size_t n = (m + HISTORY_MODES * 2 + dir * (int)i) % HISTORY_MODES;
        if (_ui_historyShown(historyModes[n]))
            return historyModes[n];
    }
    return mode;
}

/**
 * The calls of a mode, laid out as TETRA's (the calls list screen): from a
 * main screen, or from Menu > Saved calls
 */
static void _ui_historyShow(uint8_t mode, uint8_t back)
{
    _ui_callListMode(mode);
    ui_state.history_back = back;
    ui_state.calls_from_menu = (back == CALLS_MENU);
    ui_state.saved_delete_armed = false;
    ui_state.menu_selected = 0;
    _ui_callForget();
    state.ui_screen = TETRA_RECENT;
}

/**
 * 0 on a main screen: the calls of the mode in use, else of the first mode
 * whose calls are saved, else none (the page says how to save some)
 */
static void _ui_historyOpen(void)
{
    uint8_t mode = state.channel.mode;
    if (!_ui_historyShown(mode)) {
        mode = OPMODE_NONE;
        for (size_t m = 0; m < HISTORY_MODES; m++) {
            if (_ui_historyShown(historyModes[m])) {
                mode = historyModes[m];
                break;
            }
        }
    }
    ui_state.last_main_state = state.ui_screen;
#ifdef CONFIG_DPMR
    // dPMR calls are not saved: those heard since power on
    if(state.channel.mode == OPMODE_DPMR)
    {
        ui_state.menu_selected = 0;
        state.ui_screen = DMR_RECENT;
        return;
    }
#endif
    _ui_historyShow(mode, state.ui_screen);
}

#endif

/**
 * DMR keys on the main screens:
 * - #: timeslot shown, both, 1 or 2;
 * - *: only the colour code heard, or any again;
 * - 0: recent calls;
 * - red during a call (DMR, NXDN and P25): stop it, until it ends; without one,
 *   red does what it does on the screen.
 *
 * @return true if the key was used.
 */
#ifdef CONFIG_P25_RX
extern bool _ui_p25ClosePopup(void);
#endif

#if defined(CONFIG_CHLIST) && defined(CONFIG_TETRA) \
    && (defined(CONFIG_NXDN_RX) || defined(CONFIG_P25_RX))
/**
 * # and * in N and P mode: the next or previous talkgroup filter of those
 * holding talkgroups of the mode (the list's filters, shared with T mode),
 * and "All".
 *
 * @param mode: CHLIST_NXDN_NAME or CHLIST_P25_NAME.
 * @param step: +1 or -1.
 * @return false, nothing changed, if no filter holds talkgroups of it.
 */
static bool _ui_stepModeFilter(uint32_t mode, int step)
{
    size_t count = tetraIds_filterCount();
    bool any = false;
    for (size_t f = 1; f < count; f++)
        any = any || chlist_filterUsed(mode, f);
    if (!any)
        return false;
    if (tetraIds_held() != 0)
        tetraIds_release();
    size_t f = tetraIds_selectedFilter();
    if (f >= count)
        f = 0;
    for (size_t i = 0; i < count; i++) {
        f = (f + count + (size_t)step) % count;
        if (f == 0 || chlist_filterUsed(mode, f))
            break;
    }
    tetraIds_selectFilter(f);
    _ui_tetraRememberFilter();
    return true;
}
#endif

#ifdef CONFIG_NXDN_RX
/* The strongest search's candidates: list channel index and frequency */
static int16_t strongIdx[NXDN_STRONGEST_MAX];
static uint32_t strongFreq[NXDN_STRONGEST_MAX];
static uint8_t strongN;

/** A channel's group: the letters its name starts with ("GO", "OnQ") */
static void _ui_nameGroup(const char *name, char *group, size_t len)
{
    size_t n = 0;
    while((n + 1 < len) && (name[n] != '\0')
          && (((name[n] | 0x20) >= 'a') && ((name[n] | 0x20) <= 'z')))
    {
        group[n] = name[n];
        n++;
    }
    group[n] = '\0';
}

/**
 * Long # in N mode: the strongest channel of the group (memory mode: the list's
 * NXDN channels whose names start with the same letters; VFO: those within
 * 3 MHz), measured by the NXDN mode; it tunes there when it answers.
 */
static void _ui_nxdnStrongest(void)
{
    char want[sizeof(state.channel.name)], group[sizeof(state.channel.name)];
    bool memory = (state.ui_screen == MAIN_MEM);
    _ui_nameGroup(state.channel.name, want, sizeof(want));
    if(memory && (want[0] == '\0'))
        memory = false;

    strongN = 0;
    channel_t ch;
    for(int16_t i = 0; (strongN < NXDN_STRONGEST_MAX)
                       && (cps_readChannel(&ch, i) != -1); i++)
    {
        if(ch.mode != OPMODE_NXDN)
            continue;
        if(memory)
        {
            _ui_nameGroup(ch.name, group, sizeof(group));
            if(strcmp(group, want) != 0)
                continue;
        }
        else
        {
            int32_t off = (int32_t)(ch.rx_frequency
                                    - state.channel.rx_frequency);
            if((off > 3000000) || (off < -3000000))
                continue;
        }
        bool dup = false;
        for(uint8_t k = 0; k < strongN; k++)
            dup = dup || (strongFreq[k] == ch.rx_frequency);
        if(dup)
            continue;
        strongIdx[strongN] = i;
        strongFreq[strongN] = ch.rx_frequency;
        strongN++;
    }
    if(strongN > 1)
        nxdnStatus_requestStrongest(strongFreq, strongN);
    else
        strongN = 0;
}

/** The strongest search answered: to its channel (or frequency in VFO) */
static void _ui_nxdnStrongestTick(bool *sync_rtx)
{
    uint32_t hz;
    int16_t dbm;
    if((strongN == 0) || !nxdnStatus_takeStrongest(&hz, &dbm))
        return;
    for(uint8_t k = 0; (hz != 0) && (k < strongN); k++)
    {
        if((strongFreq[k] != hz) || (state.channel.mode != OPMODE_NXDN))
            continue;
        if(state.ui_screen == MAIN_MEM)
        {
            _ui_fsm_loadChannel(strongIdx[k], sync_rtx);
        }
        else
        {
            state.channel.rx_frequency = hz;
            state.channel.tx_frequency = hz;
            state.vfo_channel = state.channel;
            *sync_rtx = true;
        }
        break;
    }
    strongN = 0;
}
#endif

static bool _ui_dmrKeys(kbd_msg_t msg)
{
#if defined(CONFIG_CHLIST) && defined(CONFIG_TETRA) \
    && (defined(CONFIG_NXDN_RX) || defined(CONFIG_P25_RX))
    /* N and P mode: # and * pick the talkgroup filter */
    if(!msg.long_press && (msg.keys & (KEY_HASH | KEY_STAR))
       && ((state.channel.mode == OPMODE_NXDN)
           || (state.channel.mode == OPMODE_P25))
       && _ui_stepModeFilter((state.channel.mode == OPMODE_NXDN)
                                 ? CHLIST_NXDN_NAME : CHLIST_P25_NAME,
                             (msg.keys & KEY_HASH) ? 1 : -1))
        return true;
#endif
    if((msg.keys & KEY_ESC) && !msg.long_press)
    {
        if((state.channel.mode == OPMODE_DMR)
           && dmrStatus_stopCall(getTick()))
        {
            dmrSpeech_drop();
            return true;
        }
#ifdef CONFIG_NXDN_RX
        if((state.channel.mode == OPMODE_NXDN)
           && nxdnStatus_stopCall(getTick()))
        {
            dmrSpeech_drop();
            return true;
        }
#endif
#ifdef CONFIG_P25_RX
        if((state.channel.mode == OPMODE_P25)
           && p25Status_stopCall(getTick()))
        {
            dmrSpeech_drop();
            return true;
        }
        /* No call: close the Phase 2 call shown, not followed */
        if((state.channel.mode == OPMODE_P25) && _ui_p25ClosePopup())
            return true;
#endif
#if defined(CONFIG_DSTAR) || defined(CONFIG_YSF)
        if(((state.channel.mode == OPMODE_DSTAR)
            || (state.channel.mode == OPMODE_YSF))
           && dvStatus_stopCall())
        {
            dmrSpeech_drop();
            return true;
        }
#endif
#ifdef CONFIG_DPMR
        if((state.channel.mode == OPMODE_DPMR)
           && dpmrStatus_stopCall(getTick()))
        {
            dmrSpeech_drop();
            return true;
        }
#endif
    }

#ifdef CONFIG_NXDN_RX
    /* Long #: # alone steps the talkgroup filter */
    if((state.channel.mode == OPMODE_NXDN) && msg.long_press
       && (msg.keys & KEY_HASH))
    {
        _ui_nxdnStrongest();
        return true;
    }
#endif

#ifdef CONFIG_DPMR
    /* *: the channel code heard only, or any again, as DMR's */
    if((state.channel.mode == OPMODE_DPMR) && !msg.long_press
       && (msg.keys & KEY_STAR))
    {
        _ui_dpmrToggleCode();
        return true;
    }
#endif

    if((state.channel.mode != OPMODE_DMR) || msg.long_press)
        return false;

    if(msg.keys & KEY_HASH)
    {
        _ui_changeDmrSetting(DMR_TIMESLOT, 1);
        return true;
    }
    if(msg.keys & KEY_STAR)
    {
        struct dmrStatus ds;
        dmr_getStatus(&ds);
        if(state.settings.dmrColourCode != 0)
            state.settings.dmrColourCode = 0;
        else if(ds.ccKnown)
            state.settings.dmrColourCode = ds.colourCode + 1;
        _ui_dmrApplySettings();
        return true;
    }
#if !defined(UI_CALL_HISTORY) || !defined(CONFIG_UI_FM_SCREEN)
    // Else on release, so that a long 0 scans: _ui_vfoNumberKeys(),
    // _ui_memNumberKeys()
    if(msg.keys & KEY_0)
    {
        ui_state.last_main_state = state.ui_screen;
        ui_state.menu_selected = 0;
#ifdef UI_CALL_HISTORY
        _ui_historyOpen();
#else
        state.ui_screen = DMR_RECENT;
#endif
        return true;
    }
#endif
    return false;
}
#endif

int _ui_handleToneSelectScroll(bool direction_up);

#ifdef CONFIG_SELFTEST
static void _ui_menuBack(uint8_t prev_state);

/** Open the self test on the parts page, running the checks */
static void _ui_selfTestOpen(void)
{
    ui_state.selftest_page = SELFTEST_PAGE_PARTS;
    ui_state.selftest_scroll = 0;
    ui_state.selftest_keys_seen = 0;
    ui_state.selftest_keys_last = 0;
    ui_state.selftest_keys_long = false;
    ui_state.selftest_count = (uint8_t)selftest_run(ui_state.selftest_items,
                                                    SELFTEST_ITEMS);
    state.ui_screen = SELF_TEST;
}

/** Go to a page of the self test */
static void _ui_selfTestPage(uint8_t page)
{
    // The microphone level is measured only while it is captured
    audio_setMicMonitor(page == SELFTEST_PAGE_LIVE);
    ui_state.selftest_page = page;
    ui_state.selftest_scroll = 0;
}

/**
 * Keys of the self test. Long red leaves, long * and # change page from
 * any page. On the keys page every other key is only shown. On the others
 * short red leaves too, * and # change page, up and down scroll, and green
 * runs the checks again.
 */
/* Red twice within this long leaves the keys page of the self test */
#define SELFTEST_RED_TWICE_MS 1500

static void _ui_selfTestKey(kbd_msg_t msg)
{
    uint8_t page = ui_state.selftest_page;

    if(msg.keys == 0)
        return;

    if(page == SELFTEST_PAGE_KEYS)
    {
        ui_state.selftest_keys_seen |= msg.keys;
        ui_state.selftest_keys_last = msg.keys;
        ui_state.selftest_keys_long = msg.long_press;
    }

    bool keysPage = page == SELFTEST_PAGE_KEYS;
    bool pageKey = msg.long_press || !keysPage;

    // On the keys page red twice in a row also leaves: the first press is
    // tested as any key, the second soon after leaves
    static long long lastRed;
    if(keysPage && (msg.keys == KEY_ESC) && !msg.long_press)
    {
        long long now = getTick();
        if((lastRed != 0) && (now - lastRed) <= SELFTEST_RED_TWICE_MS)
            pageKey = true;
        lastRed = now;
    }
    else if(keysPage && (msg.keys != 0))
        lastRed = 0;

    if((msg.keys & KEY_ESC) && pageKey)
    {
        _ui_selfTestPage(SELFTEST_PAGE_PARTS);
        audio_setMicMonitor(false);
        _ui_menuBack(MENU_TOOLS);
    }
    else if((msg.keys & KEY_HASH) && pageKey)
        _ui_selfTestPage((page + 1) % SELFTEST_PAGES);
    else if((msg.keys & KEY_STAR) && pageKey)
        _ui_selfTestPage((page + SELFTEST_PAGES - 1) % SELFTEST_PAGES);
    else if(keysPage || msg.long_press)
        return;
    else if(msg.keys & (KEY_UP | KNOB_LEFT))
    {
        if(ui_state.selftest_scroll > 0)
            ui_state.selftest_scroll--;
    }
    else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
        ui_state.selftest_scroll++;
    else if((msg.keys & KEY_ENTER) && page == SELFTEST_PAGE_PARTS)
        ui_state.selftest_count =
            (uint8_t)selftest_run(ui_state.selftest_items, SELFTEST_ITEMS);
}
#endif

/* Tone picker: digits typed to jump are forgotten after this long */
#define TONE_PICK_DIGITS_MS 2000

/**
 * Green on TX tone or RX tone in Settings > FM: the kinds of tone, on the
 * one in use.
 */
static void _ui_tonePickOpen(bool tx)
{
    const channel_t *ch = &state.channel;

    ui_state.tone_pick_tx = tx;
    ui_state.tone_pick_pos = tx ? _ui_tonePickPos(ch->fm.txToneEn,
                                                  ch->fm.txTone, ch->txDcs,
                                                  ch->txDcsInv)
                                : _ui_tonePickPos(ch->fm.rxToneEn,
                                                  ch->fm.rxTone, ch->rxDcs,
                                                  ch->rxDcsInv);
    ui_state.tone_pick_kind = _ui_tonePickKind(ui_state.tone_pick_pos);
    ui_state.tone_pick_list = false;
    ui_state.tone_pick_digits[0] = '\0';
    state.ui_screen = TONE_PICK;
}

/** The channel's TX or RX tone: one of the tone picker's choices */
static void _ui_toneSet(bool tx, uint16_t pos)
{
    bool en, dcs, inv;
    uint8_t idx;

    _ui_tonePickGet(pos, &en, &idx, &dcs, &inv);
    if(tx)
    {
        state.channel.fm.txToneEn = en;
        if(en)
        {
            state.channel.fm.txTone = idx;
            state.channel.txDcs = dcs;
            state.channel.txDcsInv = inv;
        }
    }
    else
    {
        state.channel.fm.rxToneEn = en;
        if(en)
        {
            state.channel.fm.rxTone = idx;
            state.channel.rxDcs = dcs;
            state.channel.rxDcsInv = inv;
        }
    }
}

/** The choice selected becomes the channel's TX or RX tone */
static void _ui_tonePickApply(void)
{
    _ui_toneSet(ui_state.tone_pick_tx, ui_state.tone_pick_pos);
}

/** Open the list of a kind, on the choice in it if it has it */
static void _ui_tonePickList(uint8_t kind)
{
    ui_state.tone_pick_kind = kind;
    ui_state.tone_pick_list = true;
    ui_state.tone_pick_digits[0] = '\0';
    if(_ui_tonePickKind(ui_state.tone_pick_pos) != kind)
        ui_state.tone_pick_pos = _ui_tonePickStart(kind);
}

/**
 * Keys of the tone picker. On the kinds: up and down, green opens the kind's
 * list (Off is used at once), 1 to 3 open CTCSS, DCS and DCS inverted
 * straight away. In a list: up and down move one, * and # to the list of the
 * kind before or after, numbers jump to the tone or code starting with them
 * (885 for 88.5, 023 for D023), green picks, red back to the kinds.
 */
static void _ui_tonePickKey(kbd_msg_t msg, bool *sync_rtx)
{
    uint8_t kinds = _ui_tonePickKinds();
    uint8_t kind = ui_state.tone_pick_kind;
    long long now = getTick();

    if((msg.keys == 0) || msg.long_press)
        return;

    if(!ui_state.tone_pick_list)
    {
        if(input_isNumberPressed(msg))
        {
            uint8_t k = input_getPressedNumber(msg);
            if((k > TP_KIND_OFF) && (k < kinds))
                _ui_tonePickList(k);
        }
        else if(msg.keys & (KEY_UP | KNOB_LEFT))
            ui_state.tone_pick_kind = (kind + kinds - 1) % kinds;
        else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
            ui_state.tone_pick_kind = (kind + 1) % kinds;
        else if(msg.keys & KEY_ENTER)
        {
            if(kind != TP_KIND_OFF)
            {
                _ui_tonePickList(kind);
                return;
            }
            ui_state.tone_pick_pos = 0;
            _ui_tonePickApply();
            *sync_rtx = true;
            state.ui_screen = SETTINGS_FM;
        }
        else if(msg.keys & KEY_ESC)
            state.ui_screen = SETTINGS_FM;
        return;
    }

    uint16_t start = _ui_tonePickStart(kind);
    uint16_t count = _ui_tonePickEnd(kind) - start;
    uint16_t i = ui_state.tone_pick_pos - start;

    if(input_isNumberPressed(msg))
    {
        size_t n = strlen(ui_state.tone_pick_digits);
        if((now - ui_state.tone_pick_tick > TONE_PICK_DIGITS_MS)
           || (n + 1 >= sizeof(ui_state.tone_pick_digits)))
            n = 0;
        ui_state.tone_pick_digits[n] = '0' + input_getPressedNumber(msg);
        ui_state.tone_pick_digits[n + 1] = '\0';
        ui_state.tone_pick_tick = now;
        int found = _ui_tonePickFind(kind, ui_state.tone_pick_digits);
        if(found >= 0)
            ui_state.tone_pick_pos = (uint16_t)found;
        return;
    }

    ui_state.tone_pick_digits[0] = '\0';

    if(msg.keys & (KEY_UP | KNOB_LEFT))
        ui_state.tone_pick_pos = start + (i + count - 1) % count;
    else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
        ui_state.tone_pick_pos = start + (i + 1) % count;
    else if(msg.keys & (KEY_STAR | KEY_HASH))
    {
        // The kind before or after, not Off
        uint8_t lists = kinds - 1;
        uint8_t k = kind - 1;
        k = (msg.keys & KEY_STAR) ? (k + lists - 1) % lists
                                  : (k + 1) % lists;
        _ui_tonePickList(k + 1);
    }
    else if(msg.keys & KEY_ENTER)
    {
        _ui_tonePickApply();
        *sync_rtx = true;
        state.ui_screen = SETTINGS_FM;
    }
    else if(msg.keys & KEY_ESC)
    {
        ui_state.tone_pick_list = false;
        ui_state.tone_pick_digits[0] = '\0';
    }
}

/**
 * Change an FM setting (Settings > FM). Width, power and tones are the
 * current channel's, as with the side key shortcuts.
 *
 * @param item: enum settingsFMItems.
 * @param step: +1 or -1.
 */
#ifdef CONFIG_SCAN
/**
 * A frequency of Settings > Radio (Scan from, Scan to, Watch freq) one VFO
 * step up or down. Not set (0): the frequency in use. Down past the bottom
 * of its band, or up past the top: not set again.
 */
static uint32_t _ui_stepWatchFreq(uint32_t f, int step)
{
    if(f == 0)
        return state.channel.rx_frequency;
    freq_t lo, hi;
    if(!_ui_bandOf(f, &lo, &hi))
        return 0;
    f = freqStep_next(f, freq_steps[state.step_index], step);
    return ((f < lo) || (f > hi)) ? 0 : f;
}
#endif

/* Transmit timeouts (settings.txTimeout - 1), seconds */
const uint16_t tx_timeouts[] = { 30, 60, 120, 180, 300 };
const uint8_t n_tx_timeouts = sizeof(tx_timeouts) / sizeof(tx_timeouts[0]);

/* The standard repeater shifts Offset offers as a list, with the band each
 * belongs to; the sign is the Direction's. The list ends with a choice of
 * your own, typed in. */
const freq_t offset_presets[] = { 0, 100000, 600000, 1600000, 1700000,
                                  5000000, 7600000 };
const char *const offset_hints[] = { "simplex", "10 m", "2 m", "1.25 m",
                                     "6 m US", "70 cm US", "70 cm EU" };
const uint8_t n_offset_presets =
    sizeof(offset_presets) / sizeof(offset_presets[0]);

/** The distance between receive and transmit, the sign dropped */
static freq_t _ui_offsetNow(void)
{
    freq_t rx = state.channel.rx_frequency;
    freq_t tx = state.channel.tx_frequency;
    return (tx > rx) ? (tx - rx) : (rx - tx);
}

/* Auto lock steps with Up / Down, seconds; any other number can be typed */
static const uint8_t autoLocks[] = { 0, 10, 15, 30, 60, 120, 255 };

static void _ui_changeMacroLatch(bool newVal);
static void _ui_changeVoiceLevel(int variation);
static void _ui_changePhoneticSpell(bool newVal);

/**
 * Change a setting of Settings > Radio that steps (not the offset).
 *
 * @param item: enum settingsRadioItems.
 * @param step: +1 or -1.
 */
static void _ui_changeRadioSetting(uint8_t item, int step)
{
    switch (item) {
#ifdef CONFIG_SPK_BOOST
        case R_SPK_BOOST:
            state.settings.spkBoost =
                (uint8_t)((state.settings.spkBoost % 3 + 3 + step) % 3);
            break;
#endif
#if defined(CONFIG_P1_KEY) && defined(CONFIG_PROG_KEYS)
        case R_P1_KEY:
            state.settings.p1Short = (uint8_t)(1 +
                settings_keyActStep(settings_p1Short(&state.settings), step));
            break;
        case R_P1_LONG:
            state.settings.p1Long = (uint8_t)(1 +
                settings_keyActStep(settings_keyLong(state.settings.p1Long), step));
            break;
#endif
#ifdef CONFIG_PROG_KEYS
        case R_P2_LONG:
            state.settings.p2Long = (uint8_t)(1 +
                settings_keyActStep(settings_keyLong(state.settings.p2Long), step));
            break;
        case R_RED_SHORT:
            state.settings.redShort = (uint8_t)(1 +
                settings_keyActStep(settings_redShort(&state.settings), step));
            break;
        case R_RED_LONG:
            state.settings.redLong = (uint8_t)(1 +
                settings_keyActStep(settings_redLong(&state.settings), step));
            break;
        case R_P2_KEY:
            state.settings.p2Key =
                settings_keyActStep(state.settings.p2Key, step);
            break;
#endif
#ifdef CONFIG_STARTUP_SOUND
        case R_BOOT_SOUND:
            state.settings.bootSound =
                (uint8_t)((state.settings.bootSound + STARTUP_SOUND_STYLES
                           + step) % STARTUP_SOUND_STYLES);
            break;
#endif
        case R_KEY_BEEP:
            state.settings.keyBeep = !state.settings.keyBeep;
            break;
        case R_TX_OFF:
            state.settings.txOff = !state.settings.txOff;
            break;
        case R_BUSY_LOCKOUT:
            state.settings.busyLockout = !state.settings.busyLockout;
            break;
        case R_KEEP_FREQ:
            state.settings.vfoKeepFreq = !state.settings.vfoKeepFreq;
            break;
        case R_VOICE:
            _ui_changeVoiceLevel(step);
            break;
        case R_PHONETIC:
            _ui_changePhoneticSpell(!state.settings.vpPhoneticSpell);
            break;
        case R_MACRO_LATCH:
            _ui_changeMacroLatch(!state.settings.macroMenuLatch);
            break;
        case R_TX_TIMEOUT:
            state.settings.txTimeout =
                (uint8_t)((state.settings.txTimeout + n_tx_timeouts + 1 + step)
                          % (n_tx_timeouts + 1));
            break;
        case R_LOW_BAT:
        {
            int v = state.settings.lowBatPct + 5 * step;
            if (v < 0)
                v = 0;
            if (v > 50)
                v = 50;
            state.settings.lowBatPct = (uint8_t)v;
            break;
        }
        case R_AUTO_LOCK:
        {
            /* The next step up or down from the value, typed or not */
            const int n = sizeof(autoLocks) / sizeof(autoLocks[0]);
            uint8_t v = state.settings.autoLock;
            if (step > 0) {
                for (int i = 0; i < n; i++)
                    if (autoLocks[i] > v) {
                        v = autoLocks[i];
                        break;
                    }
            } else {
                for (int i = n - 1; i >= 0; i--)
                    if (autoLocks[i] < v) {
                        v = autoLocks[i];
                        break;
                    }
            }
            state.settings.autoLock = v;
            break;
        }
#ifdef CONFIG_ROGER_BEEP
        case R_TALK_PERMIT:
            state.settings.talkPermit =
                (uint8_t)((state.settings.talkPermit + TALK_PERMIT_STYLES + step)
                          % TALK_PERMIT_STYLES);
            break;
        case R_ROGER_BEEP:
            state.settings.rogerBeep =
                (uint8_t)((state.settings.rogerBeep + ROGER_BEEP_STYLES + step)
                          % ROGER_BEEP_STYLES);
            break;
#endif
#ifdef CONFIG_FM_SCRAMBLER
        case R_FM_SCRAMBLER:
            state.settings.fmScrambler =
                (uint8_t)((state.settings.fmScrambler + FM_SCRAMBLER_CODES + 1
                           + step) % (FM_SCRAMBLER_CODES + 1));
            break;
#endif
#ifdef CONFIG_FM_VSC
        case R_FM_VSC:
            state.settings.fmVsc = !state.settings.fmVsc;
            break;
#endif
#ifdef CONFIG_MORSE_ID
        case R_MORSE_ID:
            state.settings.morseIdOff = !state.settings.morseIdOff;
            break;
#endif
#ifdef CONFIG_VOX
        case R_VOX:
            state.settings.voxLevel =
                (uint8_t)((state.settings.voxLevel + VOX_LEVELS + 1 + step)
                          % (VOX_LEVELS + 1));
            break;
        case R_VOX_DELAY:
            state.settings.voxDelay =
                (uint8_t)((state.settings.voxDelay + VOX_DELAYS + step)
                          % VOX_DELAYS);
            break;
#endif
#ifdef CONFIG_SCAN
        case R_SCAN_RESUME:
            state.settings.scanResume =
                (uint8_t)((state.settings.scanResume + SCAN_RESUME_NUM + step)
                          % SCAN_RESUME_NUM);
            break;
        case R_SCAN_MODES:
            state.settings.scanAllModes = !state.settings.scanAllModes;
            break;
        case R_SCAN_LO:
            state.settings.scanRangeLo =
                _ui_stepWatchFreq(state.settings.scanRangeLo, step);
            break;
        case R_SCAN_HI:
            state.settings.scanRangeHi =
                _ui_stepWatchFreq(state.settings.scanRangeHi, step);
            break;
        case R_SCAN_STEP:
            state.settings.scanRangeStep =
                (uint8_t)((state.settings.scanRangeStep + n_freq_steps + 1
                           + step) % (n_freq_steps + 1));
            break;
        case R_DW:
            state.settings.dwEnabled =
                (uint8_t)((state.settings.dwEnabled + DW_MAX + 1 + step)
                          % (DW_MAX + 1));
            _ui_dwDefaultFreq();
            break;
        case R_DW_FREQ:
            _ui_dwSetFreq(1,
                          _ui_stepWatchFreq(state.settings.dwFreq, step));
            break;
#ifdef CONFIG_TRIPLE_WATCH
        case R_TW_FREQ:
            _ui_dwSetFreq(2,
                          _ui_stepWatchFreq(state.settings.twFreq, step));
            break;
#endif
#endif
        default:
        {
            // A mode on or off; leaving the one in use: _ui_leaveModeOff()
            uint8_t mode = _ui_radioItemMode(item);
#ifdef CONFIG_EXTRA_RAM
            if(rtx_needsExtraRam(mode) && !platform_extraRam())
                break; // Its value says why
#endif
            if(mode != OPMODE_NONE)
                settings_setModeOff(&state.settings, mode,
                                    !settings_modeOff(&state.settings, mode));
            (void)step;
            break;
        }
    }
}

/**
 * A setting of Settings > Radio with more than three choices opens them as
 * a list of their own (the picker).
 *
 * @return the number of its choices, 0 if it is not one of those.
 */
uint8_t _ui_radioChoices(uint8_t item)
{
    switch (item) {
        case R_STEP:
            return n_freq_steps;
#ifdef CONFIG_STARTUP_SOUND
        case R_BOOT_SOUND:
            return STARTUP_SOUND_STYLES;
#endif
#ifdef CONFIG_ROGER_BEEP
        case R_TALK_PERMIT:
            return TALK_PERMIT_STYLES;
        case R_ROGER_BEEP:
            return ROGER_BEEP_STYLES;
#endif
#ifdef CONFIG_PROG_KEYS
        case R_P2_KEY:
        case R_P2_LONG:
        case R_RED_SHORT:
        case R_RED_LONG:
#ifdef CONFIG_P1_KEY
        case R_P1_KEY:
        case R_P1_LONG:
#endif
            return settings_keyActs();
#endif
#ifdef CONFIG_FM_SCRAMBLER
        case R_FM_SCRAMBLER:
            return FM_SCRAMBLER_CODES + 1;
#endif
        case R_TX_TIMEOUT:
            return n_tx_timeouts + 1;
        case R_MIC_GAIN:
            return 2 * MIC_GAIN_MAX + 1;
        case R_OFFSET:
            return n_offset_presets + 1;
#ifdef CONFIG_SCAN
        case R_SCAN_STEP:
            return n_freq_steps + 1;
#endif
        default:
            return 0;
    }
}

/** @return the choice set now, for the picker */
uint8_t _ui_radioChoiceNow(uint8_t item)
{
    switch (item) {
        case R_STEP:
            return state.step_index;
#ifdef CONFIG_STARTUP_SOUND
        case R_BOOT_SOUND:
            return state.settings.bootSound;
#endif
#ifdef CONFIG_ROGER_BEEP
        case R_TALK_PERMIT:
            return state.settings.talkPermit;
        case R_ROGER_BEEP:
            return state.settings.rogerBeep;
#endif
#ifdef CONFIG_PROG_KEYS
        case R_P2_KEY:
            return settings_keyActIndex(state.settings.p2Key);
        case R_P2_LONG:
            return settings_keyActIndex(
                settings_keyLong(state.settings.p2Long));
        case R_RED_SHORT:
            return settings_keyActIndex(
                settings_redShort(&state.settings));
        case R_RED_LONG:
            return settings_keyActIndex(
                settings_redLong(&state.settings));
#ifdef CONFIG_P1_KEY
        case R_P1_KEY:
            return settings_keyActIndex(
                settings_p1Short(&state.settings));
        case R_P1_LONG:
            return settings_keyActIndex(
                settings_keyLong(state.settings.p1Long));
#endif
#endif
#ifdef CONFIG_FM_SCRAMBLER
        case R_FM_SCRAMBLER:
            return state.settings.fmScrambler;
#endif
        case R_TX_TIMEOUT:
            return state.settings.txTimeout;
        case R_MIC_GAIN:
            return (uint8_t)(state.settings.micGain + MIC_GAIN_MAX);
        case R_OFFSET:
        {
            // The standard shift set now, else the one of your own
            freq_t now = _ui_offsetNow();
            for (uint8_t i = 0; i < n_offset_presets; i++)
                if (offset_presets[i] == now)
                    return i;
            return n_offset_presets;
        }
#ifdef CONFIG_SCAN
        case R_SCAN_STEP:
            return state.settings.scanRangeStep;
#endif
        default:
            return 0;
    }
}

static void _ui_keyNote(const char *text);

/** Set a choice picked */
static void _ui_radioChoiceSet(uint8_t item, uint8_t choice)
{
    if (choice >= _ui_radioChoices(item))
        return;
    switch (item) {
        case R_STEP:
            state.step_index = choice;
            break;
#ifdef CONFIG_STARTUP_SOUND
        case R_BOOT_SOUND:
            state.settings.bootSound = choice;
            break;
#endif
#ifdef CONFIG_ROGER_BEEP
        case R_TALK_PERMIT:
            state.settings.talkPermit = choice;
            break;
        case R_ROGER_BEEP:
            state.settings.rogerBeep = choice;
            break;
#endif
#ifdef CONFIG_PROG_KEYS
        case R_P2_KEY:
            state.settings.p2Key = settings_keyActAt(choice);
            break;
        case R_P2_LONG:
            state.settings.p2Long =
                (uint8_t)(settings_keyActAt(choice) + 1);
            break;
        case R_RED_SHORT:
            state.settings.redShort =
                (uint8_t)(settings_keyActAt(choice) + 1);
            break;
        case R_RED_LONG:
            state.settings.redLong =
                (uint8_t)(settings_keyActAt(choice) + 1);
            break;
#ifdef CONFIG_P1_KEY
        case R_P1_KEY:
            state.settings.p1Short =
                (uint8_t)(settings_keyActAt(choice) + 1);
            break;
        case R_P1_LONG:
            state.settings.p1Long =
                (uint8_t)(settings_keyActAt(choice) + 1);
            break;
#endif
#endif
#ifdef CONFIG_FM_SCRAMBLER
        case R_FM_SCRAMBLER:
            state.settings.fmScrambler = choice;
            break;
#endif
        case R_TX_TIMEOUT:
            state.settings.txTimeout = choice;
            break;
        case R_MIC_GAIN:
            state.settings.micGain = (int8_t)(choice - MIC_GAIN_MAX);
            break;
        case R_OFFSET:
        {
            // A standard shift, on the side Direction has it (the last
            // choice is typed in by the caller)
            if (choice >= n_offset_presets)
                break;
            freq_t rx = state.channel.rx_frequency;
            freq_t off = offset_presets[choice];
            bool below = state.channel.tx_frequency < rx;
            if (below && off > rx)
                break;
            freq_t tx = below ? (rx - off) : (rx + off);
            if (!_ui_freq_check_limits(tx)) {
                _ui_keyNote("Out of range");
                break;
            }
            state.channel.tx_frequency = tx;
            vp_queueStringTableEntry(&currentLanguage->offset);
            vp_queueFrequency(off);
            break;
        }
#ifdef CONFIG_SCAN
        case R_SCAN_STEP:
            state.settings.scanRangeStep = choice;
            break;
#endif
        default:
            break;
    }
}

/* The keys down when a preview started; whether all were let go since */
static keyboard_t previewKeys;
static bool previewReleased;

/** A preview stops at the next key pressed: the list scrolls at full speed */
static bool _ui_previewKeyed(void)
{
    keyboard_t k = kbd_getKeys();
    if (k == 0)
        previewReleased = true;
    return (k & ~previewKeys) != 0 || (previewReleased && k != 0);
}

/**
 * A sound setting's choice played once, quietly: the boot sound, the talk
 * permit tone or the roger beep. Blocks while it plays (under a second),
 * stopped by the next key.
 */
static void _ui_radioPreviewNow(uint8_t item, uint8_t choice)
{
    previewKeys = kbd_getKeys();
    previewReleased = (previewKeys == 0);
    switch (item) {
#ifdef CONFIG_STARTUP_SOUND
        case R_BOOT_SOUND:
            startupSound_playUntil(choice, 2, _ui_previewKeyed);
            break;
#endif
#ifdef CONFIG_ROGER_BEEP
        case R_TALK_PERMIT:
            talkPermit_preview(choice, _ui_previewKeyed);
            break;
        case R_ROGER_BEEP:
            rogerBeep_preview(choice, _ui_previewKeyed);
            break;
#endif
        default:
            (void)choice;
            break;
    }
}

/* A preview waiting for the screen to show the new choice first */
static uint8_t previewItem, previewChoice;
static bool previewPending;

/**
 * The preview starts on the next UI pass, once the menu is drawn with the
 * cursor moved; dropped if another key is already waiting.
 */
static void _ui_radioPreview(uint8_t item, uint8_t choice)
{
    previewItem = item;
    previewChoice = choice;
    previewPending = true;
}

static void _ui_radioPreviewTick(void)
{
    if (!previewPending)
        return;
    previewPending = false;
    /* Not a status update waiting, those come all the time */
    for (uint8_t i = evQueue_rdPos; i != evQueue_wrPos;
         i = (uint8_t)((i + 1) % MAX_NUM_EVENTS))
        if (evQueue[i].type == EVENT_KBD)
            return;
    _ui_radioPreviewNow(previewItem, previewChoice);
}

static void _ui_changeFmSetting(uint8_t item, int step)
{
    static const uint32_t powers[] = { 1000, 2500, 5000 };
    enum vpQueueFlags queueFlags = vp_getVoiceLevelQueueFlags();
    size_t i;

    switch(item)
    {
        case FM_SQUELCH:
            if((step < 0) && (state.settings.sqlLevel > 0))
                state.settings.sqlLevel--;
            else if((step > 0) && (state.settings.sqlLevel < 15))
                state.settings.sqlLevel++;
            vp_announceSquelch(state.settings.sqlLevel, queueFlags);
            break;

        case FM_WIDTH:
            _ui_fmWidthNext(&state.channel);
            if (!state.channel.am)
                vp_announceBandwidth(state.channel.bandwidth, queueFlags);
            break;

        case FM_POWER:
            // Nearest level, then the next one up or down
            for(i = 0; i < 2 && state.channel.power > powers[i]; i++)
                ;
            if((step > 0) && (i < 2))
                i++;
            else if((step < 0) && (i > 0))
                i--;
            state.channel.power = powers[i];
            vp_announcePower(state.channel.power, queueFlags);
            break;

        case FM_TONE_MODE:
            _ui_handleToneSelectScroll(step > 0);
            vp_announceCTCSS(state.channel.fm.rxToneEn,
                             state.channel.fm.rxTone,
                             state.channel.fm.txToneEn,
                             state.channel.fm.txTone,
                             queueFlags | vpqIncludeDescriptions);
            break;

        case FM_TX_TONE: {
            uint8_t idx = state.channel.fm.txTone;
            bool dcs = state.channel.txDcs, inv = state.channel.txDcsInv;
            _ui_stepTone(&idx, &dcs, &inv, step);
            state.channel.fm.txTone = idx;
            state.channel.txDcs = dcs;
            state.channel.txDcsInv = inv;
            vp_announceCTCSS(state.channel.fm.rxToneEn,
                             state.channel.fm.rxTone,
                             state.channel.fm.txToneEn,
                             state.channel.fm.txTone, queueFlags);
            break;
        }

#ifdef CONFIG_DTMF
        case FM_TX_HASH:
            state.settings.txHash1750 = !state.settings.txHash1750;
            break;
#endif
#ifdef CONFIG_TETRA_CALLREC
        case FM_SAVE_CALLS:
            _ui_toggleSaveMode(OPMODE_FM);
            break;
#endif


        case FM_RX_TONE: {
            uint8_t idx = state.channel.fm.rxTone;
            bool dcs = state.channel.rxDcs, inv = state.channel.rxDcsInv;
            _ui_stepTone(&idx, &dcs, &inv, step);
            state.channel.fm.rxTone = idx;
            state.channel.rxDcs = dcs;
            state.channel.rxDcsInv = inv;
            vp_announceCTCSS(state.channel.fm.rxToneEn,
                             state.channel.fm.rxTone,
                             state.channel.fm.txToneEn,
                             state.channel.fm.txTone, queueFlags);
            break;
        }

        default:
            break;
    }
}

#ifdef CONFIG_FAST_COPY
/* In ui_modes.c */
extern void _ui_drawFastCopy(ui_state_t *ui_state);

/*
 * The channel in use when fast copy started from a digital mode: the radio
 * receives in FM meanwhile, and this comes back on red, or takes the
 * frequency found on green
 */
static channel_t fastCopyFrom;
static bool fastCopyDigital;

/*
 * A digital copy, once the frequency is found: the radio receives there in
 * the mode, reading the colour code, RAN or NAC and the call
 * (core/fast_copy_ids.h) until green keeps them or red cancels
 */
static bool fastCopyReading;
static freq_t fastCopyHz;

bool _ui_fastCopyReading(uint32_t *hz, uint8_t *mode)
{
    if(!fastCopyReading || (state.ui_screen != FAST_COPY))
        return false;
    *hz = fastCopyHz;
    *mode = fastCopyFrom.mode;
    return true;
}


/**
 * Status tick: a digital copy that has found its frequency goes there, in
 * its own mode, to read the codes and the call.
 */
/*
 * Reading: the frequencies tried, in turn, until one decodes. The one
 * measured first, then the channels next to it: a search by signal strength
 * can be a few kHz off, too far for a digital mode to decode.
 */
#define FAST_COPY_TRIES 8
#define FAST_COPY_TRY_MS 700
/* D-STAR repeats its sync every 420 ms only, and decodes a few kHz off too:
 * the first frequency, the likeliest, gets time for more than one */
#define FAST_COPY_TRY_DSTAR_MS 1600
static freq_t fastCopyTry[FAST_COPY_TRIES];
static uint8_t fastCopyTries;    // Frequencies in fastCopyTry
static uint8_t fastCopyTryNext;  // The one tried now
static long long fastCopyTryAt;  // Tick it was tuned
static bool fastCopyDecoded;     // Something decoded: stay there

static void _ui_fastCopyAddTry(freq_t hz)
{
    for(uint8_t i = 0; i < fastCopyTries; i++)
        if(fastCopyTry[i] == hz)
            return;
    if(fastCopyTries < FAST_COPY_TRIES)
        fastCopyTry[fastCopyTries++] = hz;
}

/** On a digital copy's frequency: tune to hz to read there */
static void _ui_fastCopyTune(freq_t hz, bool *sync_rtx)
{
    fastCopyHz = hz;
    fastCopyTryAt = getTick();
    fastCopy_readAt(hz); // The bursts there vote for the colour code
    state.channel = fastCopyFrom;
    state.channel.rx_frequency = hz;
    state.channel.tx_frequency = hz;
    state.channel.rx_only = 1; // No transmitting while it reads
    *sync_rtx = true;
}

/* In ui_modes.c: what a digital copy has read so far */
extern void _ui_fastCopyReadIds(uint32_t hz, uint8_t mode,
                                struct fastCopyIds *ids);

/** Reading, nothing decoded yet: the next frequency to try, in turn */
static void _ui_fastCopyRetry(bool *sync_rtx)
{
    if(fastCopyDecoded || (fastCopyTries < 2))
        return;
    struct fastCopyIds ids;
    _ui_fastCopyReadIds(fastCopyHz, fastCopyFrom.mode, &ids);
    bool decoded = ids.codeKnown || ids.codeHeard || ids.dstKnown;
#ifdef CONFIG_FAST_COPY_ALL
    decoded = decoded || ids.locked;
#endif
    if(decoded)
    {
        fastCopyDecoded = true;
        return;
    }
    if(getTick() - fastCopyTryAt < ((fastCopyFrom.mode == OPMODE_DSTAR)
                                    ? FAST_COPY_TRY_DSTAR_MS
                                    : FAST_COPY_TRY_MS))
        return;
    fastCopyTryNext = (uint8_t)((fastCopyTryNext + 1) % fastCopyTries);
    _ui_fastCopyTune(fastCopyTry[fastCopyTryNext], sync_rtx);
}

bool _ui_fastCopyTrying(uint8_t *n, uint8_t *of)
{
    if(!fastCopyReading || fastCopyDecoded || (fastCopyTries < 2))
        return false;
    *n = (uint8_t)(fastCopyTryNext + 1);
    *of = fastCopyTries;
    return true;
}

static void _ui_fastCopyTick(bool *sync_rtx)
{
    if(!fastCopyDigital || (state.ui_screen != FAST_COPY))
        return;
    if(fastCopyReading)
    {
        _ui_fastCopyRetry(sync_rtx);
        return;
    }

    struct fastCopyResult r;
    fastCopy_get(&r);
    if(r.state != FAST_COPY_FOUND)
        return;

    fastCopyHz = fastCopy_channel(r.hz);
    fastCopy_stop();
    fastCopyReading = true;
    fastCopyDecoded = false;
    fastCopyTries = 0;
    fastCopyTryNext = 0;
    fastCopyTryAt = getTick();
    {
        // The measurement, then the 12.5 and 6.25 kHz channels next to it,
        // then 2.5 and 5 kHz either side
        freq_t m = fastCopyHz;
#ifdef CONFIG_FAST_COPY_ALL
        // Between the usual channels, as a search is within 3 kHz: the
        // 5 kHz one next to it first, or it would settle beside it
        if((m % 5000 != 0) && (m % 6250 != 0))
            fastCopyHz = ((r.hz + 2500) / 5000) * 5000;
        _ui_fastCopyAddTry(fastCopyHz);
#endif
        _ui_fastCopyAddTry(m);
        _ui_fastCopyAddTry(((r.hz + 6250) / 12500) * 12500);
        _ui_fastCopyAddTry(((r.hz + 3125) / 6250) * 6250);
        _ui_fastCopyAddTry(m + 2500);
        _ui_fastCopyAddTry(m - 2500);
        _ui_fastCopyAddTry(m + 5000);
        _ui_fastCopyAddTry(m - 5000);
    }
    fastCopy_readAt(fastCopyHz);
    state.channel = fastCopyFrom;
    state.channel.rx_frequency = fastCopyHz;
    state.channel.tx_frequency = fastCopyHz;
    state.channel.rx_only = 1; // No transmitting while it reads
    *sync_rtx = true;
}

/**
 * @return true for a mode fast copy reads a frequency for: FM, and the
 * digital modes built in that have their own VFO.
 */
static bool _ui_fastCopyMode(uint8_t mode)
{
    switch(mode)
    {
        case OPMODE_FM:
        #ifdef CONFIG_DMR_RX
        case OPMODE_DMR:
        #endif
        #ifdef CONFIG_NXDN_RX
        case OPMODE_NXDN:
        #endif
        #ifdef CONFIG_P25_RX
        case OPMODE_P25:
        #endif
        #ifdef CONFIG_FAST_COPY_ALL
        case OPMODE_DSTAR:
        case OPMODE_YSF:
        case OPMODE_DPMR:
        #endif
            return true;
        default:
            return false;
    }
}

/**
 * Long * on the main screens, in the modes of _ui_fastCopyMode(): fast copy, reading
 * the frequency (and in FM the tone) of a radio transmitting next to this
 * one. A digital mode receives in FM while it measures.
 *
 * @return true if the key was used.
 */
static void _ui_keyNote(const char *text);

/**
 * A zone is locked: in memory mode in a zone, nothing goes to the VFO (red's
 * Chan/VFO, fast copy, the spectrum view).
 *
 * @param note: says so, naming what was asked for.
 * @return true, the note shown, if the zone keeps it from happening.
 */
static void _ui_toMemory(bool *sync_rtx);
static void _ui_toVfo(bool *sync_rtx);
static bool _ui_zoneLocked(const char *note)
{
    /* Left and right pick the zone, coming back is one key */
#if defined(CONFIG_CHLIST) && !defined(CONFIG_MEMZONE)
    if(state.bank_enabled && (state.ui_screen == MAIN_MEM))
    {
        _ui_keyNote(note);
        return true;
    }
#else
    (void)note;
#endif
    return false;
}

static void _ui_fastCopyBegin(bool *sync_rtx);
#ifdef CONFIG_SCAN
static void _ui_rangeOpen(bool copy);
#endif

static bool _ui_fastCopyKey(kbd_msg_t msg, bool *sync_rtx)
{
    if(!msg.long_press || (msg.keys != KEY_STAR)
       || !_ui_fastCopyMode(state.channel.mode))
        return false;
    if(_ui_zoneLocked("Cannot fast copy in zone"))
        return true;

    ui_state.last_main_state = state.ui_screen;
#ifdef CONFIG_SCAN
    // Where to look first, green starts it
    _ui_rangeOpen(true);
#else
    _ui_fastCopyBegin(sync_rtx);
#endif
    return true;
}

/** Fast copy starts, from the main screen last_main_state */
static void _ui_fastCopyBegin(bool *sync_rtx)
{
    fastCopyDigital = (state.channel.mode != OPMODE_FM);
    fastCopy_startAt(state.channel.mode, state.channel.rx_frequency);
    if(fastCopyDigital)
    {
        fastCopyFrom = state.channel;
        state.channel.mode = OPMODE_FM;
        state.channel.fm.rxToneEn = 0;
        state.channel.fm.txToneEn = 0;
        state.channel.rxDcs = 0;
        state.channel.txDcs = 0;
        state.channel.rx_only = 1; // No transmitting while it measures
#ifdef CONFIG_FAST_COPY_ALL
        // Any channel code is read; the setting comes back at the end
        dpmrStatus_setCode(0);
#endif
        *sync_rtx = true;
    }
    state.ui_screen = FAST_COPY;
}

/**
 * Red on the fast copy screen: stop, back to the channel it started on.
 */
static void _ui_fastCopyCancel(bool *sync_rtx)
{
    fastCopy_stop();
    fastCopy_readAt(0);
    if(fastCopyDigital)
    {
        state.channel = fastCopyFrom;
        fastCopyDigital = false;
        fastCopyReading = false;
#ifdef CONFIG_FAST_COPY_ALL
        _ui_dpmrApplySettings();
#endif
        *sync_rtx = true;
    }
    state.ui_screen = ui_state.last_main_state;
}

/**
 * Copy what fast copy found into the VFO, and go to VFO mode.
 */
static void _ui_fastCopyApply(bool *sync_rtx)
{
    struct fastCopyResult r;
    fastCopy_get(&r);

    // A digital mode: its channel, on the frequency found, as a VFO, with
    // the colour code or RAN and the talkgroup read there
    if(fastCopyDigital && (fastCopyReading || (r.state == FAST_COPY_FOUND)))
    {
        struct fastCopyIds ids;
        freq_t hz = fastCopyReading ? fastCopyHz : fastCopy_channel(r.hz);
        if(fastCopyReading)
            _ui_fastCopyReadIds(fastCopyHz, fastCopyFrom.mode, &ids);
        else
            memset(&ids, 0, sizeof(ids));

        fastCopyDigital = false;
        fastCopyReading = false;
        fastCopy_readAt(0);
        state.channel = fastCopyFrom;
        state.channel.name[0] = '\0';
        state.channel.rx_frequency = hz;
        state.channel.tx_frequency = hz;
        state.channel.rx_only = 0; // The memory channel's
        state.vfo_channel = state.channel;
        state.ui_screen = MAIN_VFO;
#ifdef CONFIG_DMR_RX
        // The VFO's codes back now: later they would replace the ones read
        _ui_vfoCodesRestore();
#endif
#ifdef CONFIG_NXDN_RX
        // NXDN: read at the rate in use, which the VFO takes
        if(state.channel.mode == OPMODE_NXDN)
            state.settings.nxdnRate = state.nxdn96 ? 1 : 0;
#endif
        // DMR: a colour code not confirmed is not kept (a wrong one would
        // be worse than the one already set): say so
        if((state.channel.mode == OPMODE_DMR) && !ids.codeKnown)
            _ui_keyNote("CC unsure: not copied");
        if(fastCopyIds_keep(&state.settings, state.channel.mode, &ids))
        {
            #ifdef CONFIG_DMR_RX
            if(state.channel.mode == OPMODE_DMR)
                _ui_dmrApplySettings();
            #endif
            #ifdef CONFIG_NXDN_RX
            if(state.channel.mode == OPMODE_NXDN)
                _ui_nxdnApplySettings();
            #endif
        }
#ifdef CONFIG_FAST_COPY_ALL
        _ui_dpmrApplySettings();
#endif
        *sync_rtx = true;
        return;
    }

    if(r.state != FAST_COPY_FOUND)
        return;

    freq_t hz = fastCopy_channel(r.hz);

    // From memory mode: the VFO, which then takes the copy
    if(ui_state.last_main_state == MAIN_MEM)
        state.channel = state.vfo_channel;

    freq_t from = state.channel.rx_frequency;
    state.channel.mode = OPMODE_FM;
    state.channel.rx_frequency = hz;
    state.channel.tx_frequency = hz;
    airBand_follow(&state.channel, from);
    state.channel.fm.rxToneEn = r.toneFound;
    state.channel.fm.txToneEn = r.toneFound;
    if(r.toneFound)
    {
        uint8_t idx = 0;
        bool dcs = (r.tone & RTX_TONE_DCS) != 0;
        if(dcs)
        {
            for(uint8_t i = 0; i < DCS_CODE_NUM; i++)
            {
                if(dcs_code[i] == (r.tone & 0x1ff))
                    idx = i;
            }
        }
        else
        {
            // The nearest CTCSS tone
            uint16_t best = 0xffff;
            for(uint8_t i = 0; i < CTCSS_FREQ_NUM; i++)
            {
                uint16_t d = (ctcss_tone[i] > r.tone) ? ctcss_tone[i] - r.tone
                                                      : r.tone - ctcss_tone[i];
                if(d < best)
                {
                    best = d;
                    idx = i;
                }
            }
        }
        bool inv = (r.tone & RTX_TONE_DCS_INV) != 0;
        state.channel.fm.rxTone = idx;
        state.channel.fm.txTone = idx;
        state.channel.rxDcs = dcs;
        state.channel.txDcs = dcs;
        state.channel.rxDcsInv = dcs && inv;
        state.channel.txDcsInv = dcs && inv;
    }
    state.vfo_channel = state.channel;
    state.ui_screen = MAIN_VFO;
    *sync_rtx = true;
}
#endif

#ifdef CONFIG_SCAN
/*
 * Scan, from a long 0: memory mode goes through the memory channels of the
 * mode in use (FM, M17, DMR or NXDN), or of all four (Settings > FM > Scan),
 * VFO mode steps the FM frequency through its band. It stops on a call: the
 * squelch open in FM, a call decoded in the digital modes. A digital channel
 * with no carrier is left at once; with one, the scan waits a little for a
 * call. T mode is left out: its control channel always transmits.
 *
 * With CONFIG_SCAN_LOOK the rtx thread looks for a signal on a batch of
 * channels at a time (core/scan_look.h), and only one with a signal is
 * received: _ui_scanLookTick(). Without it, it hops on each status update
 * (100 ms).
 */

/* After a hop, before the signal there counts: the rtx thread retunes and
 * the RSSI filter settles */
#define SCAN_SETTLE_MS 90
/* After a hop to another mode: the mode starts (audio, receiver) */
#define SCAN_SWITCH_SETTLE_MS 300
/* After the look found a signal: normal reception starts again first */
#define SCAN_HIT_SETTLE_MS 150
/* ... and the waits for a tone or a call are this much longer */
#define SCAN_HIT_EXTRA_MS 100
/* DMR's bursts: no carrier seen for this long, there is none */
#define SCAN_TDMA_QUIET_MS 250
/* A carrier on a digital channel: how long to wait for a call there. DMR
 * names a call from its header, else from a voice superframe (360 ms) */
#define SCAN_DMR_MS 900
#define SCAN_DIGITAL_MS 600
/* A carrier for the digital modes with the squelch off */
#define SCAN_CARRIER_DBM (-120)
/* A carrier on a channel with a receive tone: how long to wait for the
 * tone before going on */
#define SCAN_TONE_MS 600
/* Status updates in a row with the squelch open before stopping */
#define SCAN_OPENS 2
/* Carrier resume: going on once nothing is heard for this long */
#define SCAN_CARRIER_MS 2000
/* Time resume: going on this long after stopping */
#define SCAN_TIME_MS 5000

/**
 * @return the number of memory channels, in the bank if one is in use.
 */
static uint16_t _ui_scanChannelCount(void)
{
    if(state.bank_enabled)
    {
        bankHdr_t bank = { 0 };
        cps_readBankHeader(&bank, state.bank);
        return bank.ch_count;
    }

    channel_t ch;
    uint16_t n = 0;
    while((n < 4096) && (cps_readChannel(&ch, n) != -1))
        n++;
    return n;
}

/* Inside CONFIG_SCAN: it counts the channels with _ui_scanChannelCount() */
#ifdef CONFIG_UI_FM_SCREEN
#define UI_MEMORY_BY_MODE
#endif

#ifdef UI_MEMORY_BY_MODE
/**
 * Read a memory channel by its index in memory mode (in the bank, if one is
 * active), without selecting it.
 *
 * @return -1 if there is no such channel.
 */
static int _ui_readMemoryChannel(int32_t idx, channel_t *ch)
{
    if(state.bank_enabled)
    {
        bankHdr_t bank = { 0 };
        cps_readBankHeader(&bank, state.bank);
        if((idx < 0) || (idx >= bank.ch_count))
            return -1;
        idx = cps_readBankData(state.bank, idx);
    }

    return cps_readChannel(ch, idx);
}

/**
 * The first memory channel of a mode from one on, in a direction, wrapping
 * around: memory mode keeps to the channels of the mode it is in, FM or T
 * mode.
 *
 * @param from: index to look at first.
 * @param dir: +1 or -1.
 * @param mode: the mode.
 * @return its index, or -1 if no channel has that mode.
 */
static int32_t _ui_memoryChannelOfMode(int32_t from, int dir, uint8_t mode)
{
    uint16_t count = _ui_scanChannelCount();
    channel_t ch;

    for(uint16_t tries = 0; tries < count; tries++)
    {
        int32_t idx = ((from + dir * (int32_t)tries) % count + count) % count;
        /* Not one this radio can't tune: loading it would do nothing */
        if((_ui_readMemoryChannel(idx, &ch) != -1) && (ch.mode == mode)
           && _ui_channel_valid(&ch))
            return idx;
    }

    return -1;
}

/* The highest radio mode with a place of its own */
#define UI_MODE_MAX OPMODE_DPMR

static void _ui_keyNote(const char *text);

/**
 * "No M17 channels", "No other M17 channel": why memory mode stays where it
 * is.
 */
static void _ui_noChannelNote(uint8_t mode, bool other)
{
    static const char *const names[UI_MODE_MAX + 1] = {
        [OPMODE_FM] = "FM",         [OPMODE_M17] = "M17",
        [OPMODE_TETRA] = "TETRA",   [OPMODE_DMR] = "DMR",
        [OPMODE_NXDN] = "NXDN",     [OPMODE_P25] = "P25",
        [OPMODE_DSTAR] = "D-STAR",  [OPMODE_YSF] = "YSF",
        [OPMODE_DPMR] = "dPMR",
    };
    static char note[28];
    const char *name = ((mode <= UI_MODE_MAX) && (names[mode] != NULL))
                     ? names[mode] : "such";
    snprintf(note, sizeof(note), other ? "No other %s channel"
                                       : "No %s channels", name);
    _ui_keyNote(note);
}

/* Last memory channel used in each mode, -1 for none yet */
static int16_t memoryIndexOfMode[UI_MODE_MAX + 1] = { [0 ... UI_MODE_MAX] =
                                                          -1 };

/* Last VFO of each mode: red keeps to the mode it is in, both ways */
static channel_t vfoOfMode[UI_MODE_MAX + 1];
static bool vfoOfModeSet[UI_MODE_MAX + 1];

/**
 * The VFO to go back to from memory mode: the last one of the memory
 * channel's mode, else one on the memory channel's frequency in that mode.
 */
static void _ui_fsm_vfoOfMode(void)
{
    uint8_t mode = state.channel.mode;
    if((mode > UI_MODE_MAX) || (state.vfo_channel.mode == mode))
        return;

    if(vfoOfModeSet[mode])
    {
        state.vfo_channel = vfoOfMode[mode];
        return;
    }

    state.vfo_channel = state.channel;
    state.vfo_channel.name[0] = '\0';
    state.vfo_channel.rx_only = 0;
}

/**
 * Memory mode from the VFO: on the last channel used in the VFO's mode, or
 * the first one of that mode. Without a channel of that mode the VFO stays:
 * the last channel used would be of another mode (an M17 VFO went to the
 * DMR channel at the top of the list).
 *
 * @return as _ui_fsm_loadChannel(), -1 with no channel of the mode.
 */
static int _ui_fsm_enterMemory(bool *sync_rtx)
{
    uint8_t mode = state.channel.mode;
    int32_t from = state.channel_index;
    if((mode <= UI_MODE_MAX) && (memoryIndexOfMode[mode] >= 0))
        from = memoryIndexOfMode[mode];

    int32_t idx = _ui_memoryChannelOfMode(from, 1, mode);
#ifdef CONFIG_MEMZONE
    /* None of this mode in the zone: all channels */
    if(idx < 0 && state.bank_enabled)
    {
        state.bank_enabled = false;
        idx = _ui_memoryChannelOfMode(0, 1, mode);
    }
#endif
    if(idx < 0)
    {
        _ui_noChannelNote(mode, false);
        return -1;
    }

    return _ui_fsm_loadChannel((int16_t)idx, sync_rtx);
}

/**
 * A mode change on the main screens goes to the new mode's own place, not
 * the frequency in use (GMRS 1 in T mode, a TETRA carrier in FM): in memory
 * mode its last channel, or its first; in VFO mode its last VFO, or the
 * frequency of its first channel.
 *
 * @return false if the mode has no place of its own (no channel of that
 * mode): the frequency in use is kept, and memory mode says so.
 */
static bool _ui_fsm_toModePlace(uint8_t from, uint8_t to, bool *sync_rtx)
{
    if((from > UI_MODE_MAX) || (to > UI_MODE_MAX))
        return false;

    if(state.ui_screen == MAIN_MEM)
    {
        memoryIndexOfMode[from] = state.channel_index;
        int32_t start = (memoryIndexOfMode[to] >= 0) ? memoryIndexOfMode[to]
                                                     : 0;
        int32_t idx = _ui_memoryChannelOfMode(start, 1, to);
        if(idx < 0)
        {
            _ui_noChannelNote(to, false);
            return false;
        }
        return _ui_fsm_loadChannel((int16_t)idx, sync_rtx) != -1;
    }

    vfoOfMode[from] = state.channel;
    vfoOfModeSet[from] = true;
    /* Settings > General > Mode change: Keep freq. The VFO stays where it
     * is, in the new mode, to find which mode a signal is */
    if(state.settings.vfoKeepFreq)
    {
        freq_t rx = state.channel.rx_frequency;
        freq_t tx = state.channel.tx_frequency;
        if(vfoOfModeSet[to])
            state.channel = vfoOfMode[to];
        freq_t from = state.channel.rx_frequency;
        state.channel.mode = to;
        state.channel.rx_frequency = rx;
        state.channel.tx_frequency = tx;
        airBand_follow(&state.channel, from);
        state.channel.name[0] = '\0';
        state.vfo_channel = state.channel;
        *sync_rtx = true;
        return true;
    }
    if(vfoOfModeSet[to])
    {
        state.channel = vfoOfMode[to];
    }
    else
    {
        channel_t ch;
        int32_t idx = _ui_memoryChannelOfMode(0, 1, to);
        if((idx < 0) || (_ui_readMemoryChannel(idx, &ch) == -1))
            return false;
        state.channel = ch;
        state.channel.name[0] = '\0';
        state.channel.rx_only = 0;
    }
    state.vfo_channel = state.channel;
    *sync_rtx = true;
    return true;
}

/**
 * At power on: the frequency kept from the last power off, if it is a
 * channel of another mode (T mode on GMRS 1, FM on a TETRA carrier, as kept
 * by firmware before modes had places of their own), is replaced by the
 * first channel of the mode in use.
 */
static void _ui_checkStartChannel(void)
{
    uint8_t mode = state.channel.mode;
    if((mode != OPMODE_FM) && (mode != OPMODE_TETRA))
        return;

    uint16_t count = _ui_scanChannelCount();
    bool own = false, other = false;
    channel_t ch;
    for(uint16_t i = 0; i < count; i++)
    {
        if(_ui_readMemoryChannel(i, &ch) == -1)
            break;
        if(ch.rx_frequency != state.channel.rx_frequency)
            continue;
        if(ch.mode == mode)
            own = true;
        else
            other = true;
    }
    if(!other || own)
        return;

    int32_t idx = _ui_memoryChannelOfMode(0, 1, mode);
    if((idx < 0) || (_ui_readMemoryChannel(idx, &ch) == -1))
        return;
    state.channel = ch;
    state.channel.name[0] = '\0';
    state.channel.rx_only = 0;
    state.vfo_channel = state.channel;
}

/**
 * Up or down in memory mode: the next channel of the same mode. Without
 * another one it stays, with a note: it used to go on to the next channel of
 * the list, and so to that one's mode.
 *
 * @param dir: +1 or -1.
 */
static void _ui_fsm_stepMemory(int dir, bool *sync_rtx)
{
    /* In a zone: all its channels in turn, whatever their mode (the mode
     * follows the channel), round at the ends */
    if(state.bank_enabled)
    {
        bankHdr_t bank = { 0 };
        cps_readBankHeader(&bank, state.bank);
        int n = (int)bank.ch_count;
        for(int k = 1; k <= n; k++)
        {
            int i = (((int)state.channel_index + dir * k) % n + n) % n;
            channel_t ch;
            if((cps_readChannel(&ch, cps_readBankData(state.bank,
                                                      (uint16_t)i)) != -1)
               && !_ui_modeOn(ch.mode))
                continue;
            if(_ui_fsm_loadChannel((int16_t)i, sync_rtx) != -1)
                return;
        }
        return;
    }
    int32_t idx = _ui_memoryChannelOfMode(state.channel_index + dir, dir,
                                          state.channel.mode);
    channel_t ch;
    if((idx < 0)
       || ((idx == state.channel_index)
           && (_ui_readMemoryChannel(idx, &ch) != -1)
           && (ch.mode == state.channel.mode)))
    {
        _ui_noChannelNote(state.channel.mode, idx >= 0);
        return;
    }
    _ui_fsm_loadChannel((int16_t)idx, sync_rtx);
}
#endif /* UI_MEMORY_BY_MODE */

#ifdef CONFIG_CHLIST
/*
 * Zones (ZONE in the channel list) are the banks of memory mode: long up
 * and down go from all channels to each zone in turn and back; a zone
 * starts on its first channel, all channels on the one in use.
 */
#ifndef CONFIG_MEMZONE
static bool zoneKeyLatched; /* This hold has moved already */
static long long zoneReleasedAt; /* When up or down was let go after it */
#endif
static void _ui_keyNote(const char *text);

static bool _ui_scanTrunked(int32_t idx);

/**
 * In a zone on a trunked system that roams by itself (NXDN or P25 marked CC
 * or TRUNK with following on, or TETRA with roaming on), the zone is the
 * system: short up/down stay on it.
 */
static bool _ui_zoneTrunkLocked(void)
{
    if (!state.bank_enabled || state.ui_screen != MAIN_MEM)
        return false;
    switch (state.channel.mode) {
#ifdef CONFIG_TETRA
    case OPMODE_TETRA:
        return !state.settings.tetraRoamOff;
#endif
#ifdef CONFIG_NXDN_RX
    case OPMODE_NXDN:
        if (state.settings.nxdnNoFollow)
            return false;
        break;
#endif
#ifdef CONFIG_P25_RX
    case OPMODE_P25:
        if (state.settings.p25NoFollow)
            return false;
        break;
#endif
    default:
        return false;
    }
    return _ui_scanTrunked(state_listChannel(state.channel.mode));
}

#ifndef CONFIG_MEMZONE /* Left and right there, _ui_zoneArrows() */
static bool _ui_zoneKey(kbd_msg_t msg, bool *sync_rtx)
{
    static char note[24];
    /*
     * After a zone move, up and down do nothing until they are let go
     * (a key event with no key), and for a moment after: a hold, or a
     * bounce of the key, does not scroll the channels
     */
    long long now = getTick();
    if(zoneKeyLatched)
    {
        if(msg.keys == 0)
        {
            /* Let go */
            zoneKeyLatched = false;
            zoneReleasedAt = now;
            return false;
        }
        if(msg.keys & (KEY_UP | KEY_DOWN))
            return true;
    }
    /* A bounce of the key just let go: not a press */
    if(!msg.long_press)
        return (msg.keys & (KEY_UP | KEY_DOWN)) && (now - zoneReleasedAt < 150);
    if(!(msg.keys & (KEY_UP | KEY_DOWN))
       || (msg.keys & ~(KEY_UP | KEY_DOWN)))
        return false;
    if(zoneKeyLatched)
        return true;
    zoneKeyLatched = true;

    int n = (int)chlist_zoneCount();
    if(n == 0)
    {
        _ui_keyNote("No zones in the list");
        return true;
    }
    int dir = (msg.keys & KEY_UP) ? 1 : -1;
    /* -1 all channels, then the zones */
    int cur = state.bank_enabled ? (int)state.bank : -1;
    int next = ((cur + 1 + dir) % (n + 1) + (n + 1)) % (n + 1) - 1;

    int16_t load = 0;
    if(next < 0)
    {
        int real = state.bank_enabled
                 ? cps_readBankData(state.bank, (uint16_t)state.channel_index)
                 : state.channel_index;
        state.bank_enabled = false;
        load = (int16_t)((real < 0) ? 0 : real);
        snprintf(note, sizeof(note), "No zone");
    }
    else
    {
        state.bank_enabled = true;
        state.bank = (uint16_t)next;
        snprintf(note, sizeof(note), "Zone %s", chlist_zoneName(next));
    }
    _ui_fsm_loadChannel(load, sync_rtx);
    _ui_keyNote(note);
    return true;
}
#endif
#endif

/** @return true for a mode whose channels the scan goes through */
static bool _ui_scanModeOk(uint8_t mode)
{
    if(!_ui_modeOn(mode))
        return false;
    // A VFO scan stays in its mode; T mode's control channel always transmits
    if(state.ui_screen != MAIN_MEM)
        return mode != OPMODE_TETRA;
    // A list can have channels of a mode this firmware is built without
    switch(mode)
    {
        #ifndef CONFIG_M17
        case OPMODE_M17:
            return false;
        #endif
        #ifndef CONFIG_DMR_RX
        case OPMODE_DMR:
            return false;
        #endif
        #ifndef CONFIG_NXDN_RX
        case OPMODE_NXDN:
            return false;
        #endif
        #ifndef CONFIG_P25_RX
        case OPMODE_P25:
            return false;
        #endif
        #ifndef CONFIG_DSTAR
        case OPMODE_DSTAR:
            return false;
        #endif
        #ifndef CONFIG_YSF
        case OPMODE_YSF:
            return false;
        #endif
        #ifndef CONFIG_DPMR
        case OPMODE_DPMR:
            return false;
        #endif
        default:
            break;
    }
    /* A zone is a list picked to scan: all its channels, any mode */
    return scanZone_mode(mode, state.bank_enabled,
                         state.settings.scanAllModes, ui_state.scan_mode);
}

/**
 * @return true while a call is heard: the squelch open in FM, a call
 * decoded in the digital modes.
 */
static bool _ui_scanHeard(void)
{
    switch(state.channel.mode)
    {
        #ifdef CONFIG_DMR_RX
        case OPMODE_DMR:
        {
            struct dmrStatus ds;
            dmr_getStatus(&ds);
            for(int i = 0; i < 3; i++)
                if(ds.slot[i].active)
                    return true;
            return false;
        }
        #endif
        #ifdef CONFIG_NXDN_RX
        case OPMODE_NXDN:
        {
            struct nxdnStatus ns;
            nxdn_getStatus(&ns);
            return ns.current.active;
        }
        #endif
        #ifdef CONFIG_P25_RX
        case OPMODE_P25:
        {
            struct p25Status ps;
            p25_getStatus(&ps);
            return ps.current.active;
        }
        #endif
        #if defined(CONFIG_DSTAR) || defined(CONFIG_YSF)
        case OPMODE_DSTAR:
        case OPMODE_YSF:
        {
            struct dvStatus dv;
            dv_getStatus(&dv);
            return dv.call.active;
        }
        #endif
        #ifdef CONFIG_DPMR
        case OPMODE_DPMR:
        {
            struct dpmrStatus ps;
            dpmr_getStatus(&ps);
            return ps.current.active;
        }
        #endif
        default:
            return rtx_rxSquelchOpen();
    }
}

/**
 * A list channel of a trunked system (marked CC or TRUNK): scanning passes
 * over it, the follower finds those itself.
 */
static bool _ui_scanTrunked(int32_t idx)
{
#ifdef CONFIG_CHLIST
    struct chlistChannel c;
    if((idx >= 0) && ((size_t)idx < chlist_channelCount())
       && chlist_channel((size_t)idx, &c))
        return (c.flags & (CHLIST_CONTROL | CHLIST_TRAFFIC)) != 0;
#else
    (void)idx;
#endif
    return false;
}

/**
 * A memory channel the scan goes to: of the modes scanned, not of a trunked
 * system, not skipped.
 *
 * @param idx: its index in memory mode (in a zone, its place in it).
 * @param c: the channel.
 */
static bool _ui_scanChannelOk(int32_t idx, channel_t *c)
{
    int32_t listed = state.bank_enabled
                   ? cps_readBankData(state.bank, (uint16_t)idx) : idx;
    return !_ui_scanTrunked(listed) && (cps_readChannel(c, listed) != -1)
        && _ui_scanModeOk(c->mode) && _ui_channel_valid(c)
        && !scanSkip_has(c);
}

/** The next memory channel of the modes scanned */
static void _ui_scanHopMemory(bool *sync_rtx)
{
    uint16_t count = ui_state.scan_count;
    int32_t idx = state.channel_index;
    uint8_t mode = state.channel.mode;

    for(uint16_t tries = 0; tries < count; tries++)
    {
        idx = (idx + ui_state.scan_dir + count) % count;
        channel_t c;
        if(_ui_scanChannelOk(idx, &c)
           && (_ui_fsm_loadChannel((int16_t)idx, sync_rtx) != -1))
            break;
    }
    ui_state.scan_switched = (state.channel.mode != mode);
}

/**
 * Long 0 on a trunked NXDN or P25 control channel: look for the strongest
 * control channel of the list instead of scanning.
 *
 * @return true if a search was asked for.
 */
static bool _ui_trunkSearch(void)
{
    switch(state.channel.mode)
    {
#if defined(CONFIG_NXDN_RX) && defined(CONFIG_NXDN_ROAM)
        case OPMODE_NXDN:
        {
            struct nxdnStatus ns;
            nxdn_getStatus(&ns);
            if(!ns.control)
                return false;
            nxdnStatus_requestSearch();
            return true;
        }
#endif
#if defined(CONFIG_P25_RX) && defined(CONFIG_P25_ROAM)
        case OPMODE_P25:
        {
            struct p25Status ps;
            p25_getStatus(&ps);
            if(!ps.control)
                return false;
            p25Status_requestSearch();
            return true;
        }
#endif
        default:
            return false;
    }
}

#ifdef RX_WIDE_MIN_HZ
#define SCAN_MIN_HZ RX_WIDE_MIN_HZ
#define SCAN_MAX_HZ RX_WIDE_MAX_HZ
#else
#define SCAN_MIN_HZ (platform_getHwInfo()->vhf_minFreq * 1000000u)
#define SCAN_MAX_HZ (platform_getHwInfo()->uhf_maxFreq * 1000000u)
#endif

/* The VFO scan goes everywhere, not from Scan from to Scan to: chosen last on
 * its screen, until power off */
static bool scanEverywhere;

/** From and To as set, 0 for the edge of the band: of the other end's band,
 * or with neither set of the one rx is in */
static void _ui_rangeEnds(freq_t from, freq_t to, freq_t rx, freq_t *lo,
                          freq_t *hi)
{
    const hwInfo_t *hw = platform_getHwInfo();
    freq_t blo, bhi;

    if(!_ui_bandOf((from != 0) ? from : (to != 0) ? to : rx, &blo, &bhi))
    {
        blo = hw->uhf_minFreq * 1000000u;
        bhi = hw->uhf_maxFreq * 1000000u;
    }
    *lo = (from != 0) ? from : blo;
    *hi = (to != 0) ? to : bhi;
}

/** The step of the VFO scan: Settings > Scan > Scan step, else the VFO's */
static freq_t _ui_scanStep(void)
{
    uint8_t n = state.settings.scanRangeStep;
    return freq_steps[((n != 0) && (n <= n_freq_steps)) ? n - 1
                                                        : state.step_index];
}

/**
 * What a VFO scan starting on rx goes through: everywhere, or Settings > Scan
 * > Scan from / Scan to, which its screen sets too (_ui_rangeKey()). Either
 * not set: the band's edge.
 */
static void _ui_scanRange(freq_t rx, freq_t *lo, freq_t *hi)
{
    if(scanEverywhere)
    {
        *lo = SCAN_MIN_HZ;
        *hi = SCAN_MAX_HZ;
        return;
    }
    _ui_rangeEnds(state.settings.scanRangeLo, state.settings.scanRangeHi, rx,
                  lo, hi);
}

/** The VFO scan to a frequency, with the shift in use */
static void _ui_scanTuneVfo(freq_t rx, bool *sync_rtx)
{
    freq_t from = state.channel.rx_frequency;
    int32_t shift = (int32_t)(state.channel.tx_frequency - from);

    state.channel.rx_frequency = rx;
    state.channel.tx_frequency = rx + shift;
    if(!_ui_freq_check_limits(state.channel.tx_frequency))
        state.channel.tx_frequency = rx;
    airBand_follow(&state.channel, from);
    state.vfo_channel = state.channel;
    *sync_rtx = true;
}

/** The next frequency, one step on, within the range scanned */
static void _ui_scanHopVfo(bool *sync_rtx)
{
    _ui_scanTuneVfo(scanRange_next(state.channel.rx_frequency,
                                   ui_state.scan_dir, _ui_scanStep(),
                                   ui_state.scan_lo, ui_state.scan_hi),
                    sync_rtx);
}

/** The squelch in dBm, as OpMode_FM: FM opens more than 1 dB above it */
static rssi_t _ui_scanSquelch(void)
{
    return -127 + (state.settings.sqlLevel * 66) / 15;
}

/** A digital channel with more than this has a carrier, dBm */
static rssi_t _ui_scanCarrier(void)
{
    return (state.settings.sqlLevel == 0) ? SCAN_CARRIER_DBM
                                          : _ui_scanSquelch();
}

#ifdef CONFIG_SCAN_LOOK
/* A batch is about this long: the screen follows at that pace, ms */
#define SCAN_LOOK_BATCH_MS 150
/* The channel shown moves on at most this often, ms */
#define SCAN_LOOK_SHOW_MS 100

/* The batch being looked at: memory indexes, or VFO frequencies */
static uint32_t scanLookAt[SCAN_LOOK_MAX];
static uint8_t scanLookMode[SCAN_LOOK_MAX];
static uint8_t scanLookN;
static bool scanLookAll;        /* It is all the channels there are */
static uint32_t scanLookPos;    /* The last one looked at */
static long long scanLookShown; /* When the channel shown moved */
static long long scanModeShown; /* ... and when to one of another mode */
static int32_t scanMissed = -1; /* Received last, a signal but no call */
static freq_t scanLeft;         /* VFO: where the sweep stopped last */

/* VFO, digital modes: signals received without a call (another mode's, a
 * control channel). Each took a second: passed over for a while */
#define SCAN_NO_CALL_MS 60000
/* ... a radio next to this one, not for long: more likely its call was missed
 * or had just ended */
#define SCAN_NO_CALL_NEAR_MS 5000
#define SCAN_NEAR_DBM (-60)
static struct {
    freq_t hz;
    long long until;
} scanNoCall[SCAN_SWEEP_SKIPS];
static uint8_t scanNoCallAt;

/**
 * A digital channel received like the one just left without a call (the same
 * frequency, mode and codes, such as one with and one without a key): the
 * other modes on that frequency are tried before it.
 *
 * @param idx: its index in memory mode.
 */
static bool _ui_scanMissedToo(int32_t idx)
{
#ifdef CONFIG_CHLIST
    struct chlistChannel a, b;
    if(scanMissed < 0)
        return false;
    int32_t la = scanMissed, lb = idx;
    if(state.bank_enabled)
    {
        la = cps_readBankData(state.bank, (uint16_t)la);
        lb = cps_readBankData(state.bank, (uint16_t)lb);
    }
    // Saved channels, past the list, are not compared
    return (la >= 0) && (lb >= 0) && chlist_channel((size_t)la, &a)
        && chlist_channel((size_t)lb, &b) && scanZone_sameSignal(&a, &b);
#else
    (void)idx;
    return false;
#endif
}

/**
 * Give the rtx thread the next channels to look at, on from scanLookPos.
 *
 * @param here: that one first.
 * @return false if there are none, or the look cannot run now.
 */
static bool _ui_scanLookPost(bool here)
{
    struct scanLookItem items[SCAN_LOOK_MAX];
    unsigned n = 0, ms = 0;

    scanLookAll = false;
#ifdef CONFIG_BCAST_FM
    // It plays on between the hops only without the look
    if(bcast_requested())
        return false;
#endif

    if(state.ui_screen == MAIN_MEM)
    {
        int32_t count = ui_state.scan_count;
        int32_t idx = (int32_t)scanLookPos;
        for(int32_t tries = 0; (n < SCAN_LOOK_MAX)
                               && (ms < SCAN_LOOK_BATCH_MS); tries++)
        {
            if(tries == count)
            {
                scanLookAll = true;
                break;
            }
            if((tries > 0) || !here)
                idx = (idx + ui_state.scan_dir + count) % count;
            channel_t c;
            if(!_ui_scanChannelOk(idx, &c) || _ui_scanMissedToo(idx))
                continue;
            bool fm = (c.mode == OPMODE_FM);
            items[n].hz = c.rx_frequency;
            items[n].open = fm ? _ui_scanSquelch() + 1 : _ui_scanCarrier();
            items[n].wide = fm && (c.bandwidth == BW_25);
            items[n].tdma = (c.mode == OPMODE_DMR);
            ms += SCAN_LOOK_COST_MS + (items[n].tdma ? SCAN_LOOK_TDMA_MS : 0);
            scanLookMode[n] = c.mode;
            scanLookAt[n++] = (uint32_t)idx;
        }
    }
    else
    {
        /* The whole range at once: the rtx thread goes round it by itself */
        uint8_t mode = state.channel.mode;
        struct scanSweep sw = {
            .lo = ui_state.scan_lo,
            .hi = ui_state.scan_hi,
            .step = _ui_scanStep(),
            .start = scanLookPos,
            .left = scanLeft,
            .open = (mode == OPMODE_FM) ? _ui_scanSquelch() + 1
                                        : _ui_scanCarrier(),
            .dir = ui_state.scan_dir,
            .tdma = (mode == OPMODE_DMR),
        };
        for(unsigned i = 0; i < SCAN_SWEEP_SKIPS; i++)
            if(getTick() < scanNoCall[i].until)
                sw.skip[sw.nSkip++] = scanNoCall[i].hz;
        if(scanEverywhere)
        {
            sw.holeLo = SCAN_SWEEP_BCAST_LO;
            sw.holeHi = SCAN_SWEEP_BCAST_HI;
        }
        if(!here || (sw.start < sw.lo) || (sw.start > sw.hi))
            sw.start = scanRange_next(sw.start, sw.dir, sw.step, sw.lo, sw.hi);
        scanLook_startSweep(&sw);
        return true;
    }

    if(n == 0)
        return false;
    scanLookN = (uint8_t)n;
    scanLook_start(items, scanLookN);
    return true;
}

/** Receive, and show, a channel of the batch */
static void _ui_scanLookGo(unsigned i, bool *sync_rtx)
{
    _ui_fsm_loadChannel((int16_t)scanLookAt[i], sync_rtx);
}

/**
 * Nothing in the batch: the channel shown moves on, to one of the mode in
 * use, as changing the mode takes longer than the batch. In a zone now and
 * then to one of another mode, so that all of it is seen to be scanned. It
 * is received too: PTT transmits on the channel shown.
 */
static void _ui_scanLookShow(long long now, bool *sync_rtx)
{
    if(now - scanLookShown < SCAN_LOOK_SHOW_MS)
        return;
    if(state.ui_screen != MAIN_MEM)
    {
        // The VFO's sweep: where it is
        scanLookShown = now;
        _ui_scanTuneVfo(scanLook_sweepAt(), sync_rtx);
        return;
    }
    uint32_t on = (uint32_t)state.channel_index;
    bool anyMode = state.bank_enabled
                && (now - scanModeShown >= SCAN_SHOW_MODE_MS);
    int go = scanZone_show(scanLookAt, scanLookMode, scanLookN, scanLookAll,
                           on, state.channel.mode, anyMode);
    if(go < 0)
        return;
    scanLookShown = now;
    if(scanLookMode[go] != state.channel.mode)
        scanModeShown = now;
    _ui_scanLookGo((unsigned)go, sync_rtx);
}
#endif /* CONFIG_SCAN_LOOK */

static void _ui_scanHop(long long now, bool *sync_rtx)
{
    ui_state.scan_switched = false;
    if(state.ui_screen == MAIN_MEM)
        _ui_scanHopMemory(sync_rtx);
    else
        _ui_scanHopVfo(sync_rtx);

    ui_state.scan_stopped = false;
    ui_state.scan_opens = 0;
    ui_state.scan_tick = now;
#ifdef CONFIG_SCAN_LOOK
    ui_state.scan_hit = false;
    scanMissed = -1;
    scanLookShown = now;
    scanModeShown = now;
    scanLookPos = (state.ui_screen == MAIN_MEM)
                ? (uint32_t)state.channel_index : state.channel.rx_frequency;
    ui_state.scan_looking = _ui_scanLookPost(true);
    if(!ui_state.scan_looking)
        scanLook_stop();
#endif
}

/** Nothing to stop on here: on, without setting up the next channel first */
static void _ui_scanGoOn(long long now, bool *sync_rtx)
{
#ifdef CONFIG_SCAN_LOOK
    scanLookPos = (state.ui_screen == MAIN_MEM)
                ? (uint32_t)state.channel_index : state.channel.rx_frequency;
    if(_ui_scanLookPost(false))
    {
        ui_state.scan_looking = true;
        ui_state.scan_hit = false;
        ui_state.scan_opens = 0;
        return;
    }
#endif
    _ui_scanHop(now, sync_rtx);
}

/** The memory channel in use: skipped by the scan from now on, or not */
static void _ui_scanSkipKey(void)
{
    channel_t c;
    // The channel in use, the way the scan reads it (a zone place, or the
    // list index): channels saved on the radio have listIndex -1
    int32_t listed = state.bank_enabled
                   ? cps_readBankData(state.bank, state.channel_index)
                   : state.channel_index;
    if((state.ui_screen != MAIN_MEM)
       || (cps_readChannel(&c, listed) == -1))
    {
        _ui_keyNote("Channels only");
        return;
    }
    int r = scanSkip_toggle(&c);
    _ui_keyNote((r > 0) ? "Skipped in scan"
                        : (r == 0) ? "Scanned again" : "Skip list full");
}

static void _ui_scanStop(void)
{
    ui_state.scan_on = false;
    ui_state.scan_stopped = false;
#ifdef CONFIG_SCAN_LOOK
    ui_state.scan_looking = false;
    ui_state.scan_hit = false;
    scanLook_stop();
#endif
}

/**
 * Long 0 on the main screens: scan upwards. In memory mode from FM, M17, DMR
 * or NXDN, at once; in VFO mode the RANGE_SETUP screen first, where green
 * starts it.
 */
static void _ui_scanBegin(bool *sync_rtx);

static void _ui_scanStart(bool *sync_rtx)
{
    ui_state.scan_mode = state.channel.mode;
    /* In a zone the channel on can be one not scanned (TETRA, trunked):
     * the scan starts from it all the same */
    if(!_ui_scanModeOk(state.channel.mode)
       && !((state.ui_screen == MAIN_MEM) && state.bank_enabled))
        return;

    // In VFO mode, whichever mode: from where to where first
    if(state.ui_screen != MAIN_MEM)
    {
        _ui_rangeOpen(false);
        return;
    }
    else
    {
        ui_state.scan_count = _ui_scanChannelCount();
        if(ui_state.scan_count < 2)
            return;
#ifdef CONFIG_CHLIST
        if(state.bank_enabled)
        {
            // How many of its channels: any mode, less those passed over
            unsigned n = 0;
            for(uint16_t i = 0; i < ui_state.scan_count; i++)
            {
                channel_t c;
                n += _ui_scanChannelOk(i, &c);
            }
            if(n == 0)
            {
                _ui_keyNote("Nothing to scan in zone");
                return;
            }
            static char note[28];
            const char *z = chlist_zoneName(state.bank);
            snprintf(note, sizeof(note), "Scan %.10s: %u ch", z ? z : "zone",
                     n);
            _ui_keyNote(note);
        }
#endif
    }

    _ui_scanBegin(sync_rtx);
}

/** The scan starts, on the main screen */
static void _ui_scanBegin(bool *sync_rtx)
{
    ui_state.scan_mode = state.channel.mode;
    ui_state.scan_from_index = (int16_t)state.channel_index;
    ui_state.scan_from = state.channel;
    _ui_scanRange(state.channel.rx_frequency, &ui_state.scan_lo,
                  &ui_state.scan_hi);
#ifdef CONFIG_SCAN_LOOK
    scanLeft = 0;
    memset(scanNoCall, 0, sizeof(scanNoCall));
#endif
    ui_state.scan_on = true;
    ui_state.scan_dir = 1;
    _ui_scanHop(getTick(), sync_rtx);
}

#ifdef CONFIG_FAST_COPY
/* Fast copy's range, as chosen last on its screen, until power off: 0 for the
 * edge of the band. Not chosen yet (COPY_AS_BEFORE): the band for a search
 * (DMR, P25), anywhere for the counter (FM, NXDN) */
static freq_t copyFrom, copyTo;
static enum { COPY_AS_BEFORE = 0, COPY_RANGE, COPY_ANYWHERE } copyWhere;
#endif

/** The RANGE_SETUP screen's figures, after anything changed */
static void _ui_rangeUpdate(void)
{
    struct rangeSetup *r = &ui_state.range;
    freq_t rx = state.channel.rx_frequency;

    r->wrong = NULL;
    r->step = _ui_scanStep();
    r->vfoStep = (state.settings.scanRangeStep == 0);
#ifdef CONFIG_FAST_COPY
    if(r->copy)
    {
        _ui_rangeEnds(copyFrom, copyTo, rx, &r->lo, &r->hi);
        r->step = FCSWEEP_STEP_HZ;
        r->ms = r->sweeps ? fcSweep_passMs(r->hi - r->lo) : 0;
        r->allMs = r->sweeps ? fcSweep_passMs(SCAN_MAX_HZ - SCAN_MIN_HZ) : 0;
    }
    else
#endif
    {
        _ui_rangeEnds(state.settings.scanRangeLo, state.settings.scanRangeHi,
                      rx, &r->lo, &r->hi);
#ifdef CONFIG_SCAN_LOOK
        bool tdma = (r->mode == OPMODE_DMR);
        r->ms = scanSweep_passMs(r->lo, r->hi, r->step, tdma);
        r->allMs = scanSweep_passMs(SCAN_MIN_HZ, SCAN_MAX_HZ
                       - (SCAN_SWEEP_BCAST_HI - SCAN_SWEEP_BCAST_LO), r->step,
                       tdma);
#endif
    }

    switch(scanRange_check(r->lo, r->hi, r->copy ? 1u : r->step, SCAN_MIN_HZ,
                           SCAN_MAX_HZ))
    {
        case SCAN_RANGE_LIMITS:
            r->wrong = "Only 18 to 600 MHz";
            break;
        case SCAN_RANGE_BACKWARD:
            r->wrong = "To is below From";
            break;
        case SCAN_RANGE_NARROW:
            r->wrong = r->copy ? "From and To are the same"
                               : "Less than one step";
            break;
        default:
            break;
    }
    if(r->wrong != NULL)
        r->ms = 0;
}

/**
 * Before a VFO scan (long 0) or a fast copy (long *): from where to where, on
 * what was chosen last, so that green starts the same again.
 */
static void _ui_rangeOpen(bool copy)
{
    struct rangeSetup *r = &ui_state.range;

    memset(r, 0, sizeof(*r));
    r->copy = copy;
    bool all = scanEverywhere;
#ifdef CONFIG_FAST_COPY
    if(copy)
    {
        r->sweeps = (state.channel.mode == OPMODE_DMR)
                 || (state.channel.mode == OPMODE_P25);
        all = (copyWhere == COPY_ANYWHERE)
           || ((copyWhere == COPY_AS_BEFORE) && !r->sweeps);
    }
#endif
    r->row = all ? RS_ALL : RS_START;
    if(!copy)
    {
        ui_state.last_main_state = state.ui_screen;
        r->memory = (state.ui_screen == MAIN_MEM);
        // T mode has its own finder
        r->mode = (state.channel.mode == OPMODE_TETRA) ? OPMODE_FM
                                                       : state.channel.mode;
#ifdef CONFIG_CHLIST
        if(r->memory && state.bank_enabled)
            r->zone = chlist_zoneName(state.bank);
#endif
        if(r->memory)
            r->row = RS_CHANNELS;
    }
    _ui_rangeUpdate();
    state.ui_screen = RANGE_SETUP;
}

static void _ui_setMode(uint8_t next, bool *sync_rtx,
                        enum vpQueueFlags queueFlags);

/**
 * To the main screen for a VFO scan, or a frequency it found: on the VFO, in
 * a mode.
 *
 * @return false if it cannot go there, the reason shown on the main screen.
 */
static bool _ui_scanToVfo(uint8_t mode, bool *sync_rtx)
{
    state.ui_screen = ui_state.last_main_state;
    if(_ui_zoneLocked("In a zone: channels only"))
        return false;
    if(!_ui_modeOn(mode))
    {
        _ui_keyNote("That mode is turned off");
        return false;
    }
    if(state.ui_screen == MAIN_MEM)
        _ui_toVfo(sync_rtx);
    if(state.channel.mode != mode)
        _ui_setMode(mode, sync_rtx, vp_getVoiceLevelQueueFlags());
    ui_state.last_main_state = state.ui_screen;
    return state.channel.mode == mode;
}

/** Green on Scan channels: the zone's, or the mode's as a long 0 does */
static void _ui_scanChannels(bool *sync_rtx)
{
    state.ui_screen = ui_state.last_main_state;
    if(state.ui_screen != MAIN_MEM)
        _ui_toMemory(sync_rtx);
    if(state.ui_screen != MAIN_MEM)
        return; // No channel of this mode: said by _ui_toMemory()
    ui_state.last_main_state = MAIN_MEM;
    if((state.channel.mode == OPMODE_TETRA) && !state.bank_enabled)
    {
        _ui_keyNote("TETRA: use TETRA finder");
        return;
    }
    _ui_scanStart(sync_rtx);
    if(!ui_state.scan_on && (_ui_scanChannelCount() < 2))
        _ui_keyNote("Only one channel to scan");
}

/* After uiModes[] */
static uint8_t _ui_scanNextMode(uint8_t mode, bool down);

/** Green on the first or the last row of RANGE_SETUP */
static void _ui_rangeStart(bool all, bool *sync_rtx)
{
    struct rangeSetup *r = &ui_state.range;

    _ui_rangeUpdate();
    if(!all && (r->wrong != NULL))
        return;
    state.ui_screen = ui_state.last_main_state;
#ifdef CONFIG_FAST_COPY
    if(r->copy)
    {
        copyWhere = all ? COPY_ANYWHERE : COPY_RANGE;
        fastCopy_setRange(all ? SCAN_MIN_HZ : r->lo, all ? SCAN_MAX_HZ : r->hi,
                          all);
        _ui_fastCopyBegin(sync_rtx);
        return;
    }
#endif
    freq_t lo = r->lo, hi = r->hi;
    if(!_ui_scanToVfo(r->mode, sync_rtx))
        return;
    // The band shown, also if the VFO was left in another one
    freq_t rx = state.channel.rx_frequency;
    if(!all && ((rx < lo) || (rx > hi)))
        _ui_scanTuneVfo(lo, sync_rtx);
    scanEverywhere = all;
    _ui_scanBegin(sync_rtx);
}

/** The digits typed for From or To are taken, and on to the next row */
static void _ui_rangeTyped(void)
{
    struct rangeSetup *r = &ui_state.range;
    bool from = (r->typing == RS_FROM);
    freq_t hz = scanRange_typed(r->digits);

    r->typing = 0;
    if((hz != 0) && ((hz < SCAN_MIN_HZ) || (hz > SCAN_MAX_HZ)))
    {
        r->refused = "Only 18 to 600 MHz";
        return;
    }
#ifdef CONFIG_FAST_COPY
    if(r->copy)
        *(from ? &copyFrom : &copyTo) = hz;
    else
#endif
    if(from)
        state.settings.scanRangeLo = hz;
    else
        state.settings.scanRangeHi = hz;
    r->row = from ? RS_TO : RS_START;
}

/**
 * Keys on the RANGE_SETUP screen, as the TETRA finder's: up and down pick a
 * row, digits type From or To (from the first row: From), green starts the
 * scan, or takes what was typed, red leaves.
 */
static void _ui_rangeKey(kbd_msg_t msg, bool *sync_rtx)
{
    struct rangeSetup *r = &ui_state.range;
    bool up = (msg.keys & (KEY_UP | KNOB_LEFT)) != 0;
    bool down = (msg.keys & (KEY_DOWN | KNOB_RIGHT)) != 0;

    if(msg.keys == 0)
        return;
    r->refused = NULL;

    if((r->typing == RS_STEP) || (r->typing == RS_MODE)
       || (r->typing == RS_RESUME))
    {
        unsigned n = (unsigned)n_freq_steps + 1u;
        unsigned v = state.settings.scanRangeStep;
        if((up || down) && (r->typing == RS_MODE))
            r->mode = _ui_scanNextMode(r->mode, down);
        else if((up || down) && (r->typing == RS_RESUME))
            state.settings.scanResume =
                (uint8_t)((state.settings.scanResume
                           + (up ? 1 : SCAN_RESUME_NUM - 1))
                          % SCAN_RESUME_NUM);
        else if(up || down)
            state.settings.scanRangeStep =
                (uint8_t)((v + (up ? 1u : n - 1u)) % n);
        else if(msg.keys & (KEY_ENTER | KEY_ESC))
            r->typing = 0;
    }
    else if(r->typing != 0)
    {
        size_t len = strlen(r->digits);
        if(msg.keys & KEY_ENTER)
            _ui_rangeTyped();
        else if(msg.keys & KEY_ESC)
            r->typing = 0;
        else if(up || down || (msg.keys & (KEY_LEFT | KEY_RIGHT)))
        {
            if(len > 0)
                r->digits[len - 1] = '\0';
        }
        else if(input_isNumberPressed(msg) && !msg.repeat
                && (len < sizeof(r->digits) - 1))
        {
            r->digits[len] = (char)('0' + input_getPressedNumber(msg));
            r->digits[len + 1] = '\0';
        }
    }
    else if(input_isNumberPressed(msg))
    {
        if(!msg.repeat && ((r->row == RS_START) || (r->row == RS_FROM)
                           || (r->row == RS_TO)))
        {
            if(r->row == RS_START)
                r->row = RS_FROM;
            r->typing = r->row;
            r->digits[0] = (char)('0' + input_getPressedNumber(msg));
            r->digits[1] = '\0';
        }
    }
    else if(up || down)
    {
        do
            r->row = (uint8_t)((r->row + (down ? 1 : RS_ROWS - 1)) % RS_ROWS);
        while(r->copy && ((r->row == RS_STEP) || (r->row > RS_ALL)));
    }
    else if(msg.keys & KEY_ENTER)
    {
        if((r->row == RS_START) || (r->row == RS_ALL))
        {
            _ui_rangeStart(r->row == RS_ALL, sync_rtx);
            return;
        }
        if(r->row == RS_CHANNELS)
        {
            _ui_scanChannels(sync_rtx);
            return;
        }
        if(r->row == RS_FOUND)
        {
            ui_state.menu_selected = 0;
            state.ui_screen = SCAN_FOUND;
            return;
        }
        r->typing = r->row;
        r->digits[0] = '\0';
    }
    else if(msg.keys & KEY_ESC)
    {
        state.ui_screen = ui_state.last_main_state;
        return;
    }
    _ui_rangeUpdate();
}

/**
 * The frequencies the VFO scan found: up and down pick one, green tunes it in
 * the mode it was heard in, red goes back to the screen before the scan.
 */
static void _ui_scanFoundKey(kbd_msg_t msg, bool *sync_rtx)
{
    const struct scanFound *f = &ui_state.found;

    if(msg.keys & KEY_ESC)
    {
        state.ui_screen = RANGE_SETUP;
        return;
    }
    if(f->n == 0)
        return;
    if(ui_state.menu_selected >= f->n)
        ui_state.menu_selected = 0;
    if(msg.keys & (KEY_UP | KNOB_LEFT))
        ui_state.menu_selected = (ui_state.menu_selected > 0)
                               ? ui_state.menu_selected - 1
                               : (uint8_t)(f->n - 1);
    else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
        ui_state.menu_selected = (uint8_t)((ui_state.menu_selected + 1)
                                           % f->n);
    else if(msg.keys & KEY_ENTER)
    {
        freq_t hz = f->e[ui_state.menu_selected].hz;
        uint8_t mode = f->e[ui_state.menu_selected].mode;
        ui_state.menu_selected = 0;
        if(_ui_scanToVfo(mode, sync_rtx))
            _ui_scanTuneVfo(hz, sync_rtx);
    }
}

/** Who is heard now, for the list of frequencies found; "" if not named */
static void _ui_scanWho(char *buf, size_t len)
{
    buf[0] = '\0';
    switch(state.channel.mode)
    {
        #ifdef CONFIG_DMR_RX
        case OPMODE_DMR:
        {
            struct dmrStatus ds;
            dmr_getStatus(&ds);
            for(int i = 0; i < 3; i++)
            {
                const struct dmrCall *c = &ds.slot[i].call;
                if(ds.slot[i].active && c->ids)
                {
                    sniprintf(buf, len, "%s%lu from %lu", c->group ? "TG " : "",
                              (unsigned long)c->dst, (unsigned long)c->src);
                    return;
                }
            }
            break;
        }
        #endif
        #ifdef CONFIG_NXDN_RX
        case OPMODE_NXDN:
        {
            struct nxdnStatus ns;
            nxdn_getStatus(&ns);
            const struct nxdnCall *c = &ns.current.call;
            if(ns.current.active && c->ids)
                sniprintf(buf, len, "%s%u from %u", c->group ? "TG " : "",
                          (unsigned)c->dst, (unsigned)c->src);
            break;
        }
        #endif
        #ifdef CONFIG_P25_RX
        case OPMODE_P25:
        {
            struct p25Status ps;
            p25_getStatus(&ps);
            const struct p25Call *c = &ps.current.call;
            if(ps.current.active && c->ids)
                sniprintf(buf, len, "%s%lu from %lu", c->group ? "TG " : "",
                          (unsigned long)c->dst, (unsigned long)c->src);
            else if(ps.current.active && c->dstKnown)
                sniprintf(buf, len, "TG %lu", (unsigned long)c->dst);
            break;
        }
        #endif
        #if defined(CONFIG_DSTAR) || defined(CONFIG_YSF)
        case OPMODE_DSTAR:
        case OPMODE_YSF:
        {
            struct dvStatus dv;
            dv_getStatus(&dv);
            if(dv.call.active && (dv.call.src[0] != '\0'))
                sniprintf(buf, len, "from %s", dv.call.src);
            break;
        }
        #endif
        #ifdef CONFIG_DPMR
        case OPMODE_DPMR:
        {
            struct dpmrStatus ps;
            char id[DPMR_ID_TEXT];
            dpmr_getStatus(&ps);
            if(ps.current.active && ps.current.call.ownKnown)
            {
                dpmr_idText(ps.current.call.own, id);
                sniprintf(buf, len, "from %s", id);
            }
            break;
        }
        #endif
        default:
            break;
    }
}

/** Before _ui_scanTick(): the last frequency found, while still tuned to it */
static void _ui_scanFoundTick(long long now)
{
    if(!ui_state.found.live)
        return;
    char who[SCAN_FOUND_WHO];
    _ui_scanWho(who, sizeof(who));
    scanFound_heard(&ui_state.found, state.channel.rx_frequency,
                    state.channel.mode, _ui_scanHeard(), who, now);
}

/** Stopped on the keypad: back on the channel it started from */
static void _ui_scanStopBack(bool *sync_rtx)
{
    _ui_scanStop();
    if(state.ui_screen == MAIN_MEM)
    {
        _ui_fsm_loadChannel(ui_state.scan_from_index, sync_rtx);
    }
    else
    {
        state.channel = ui_state.scan_from;
        state.vfo_channel = state.channel;
        *sync_rtx = true;
    }
}

/**
 * Keys while scanning: up and down turn it that way and hop at once; green
 * while it waits on a signal stops it there, any other key stops it back on
 * the channel it started from.
 *
 * @return true if the key was used.
 */
static bool _ui_scanKey(kbd_msg_t msg, bool *sync_rtx)
{
    if(!ui_state.scan_on)
        return false;

    // Releases, and the long press of the key that started it
    if((msg.keys == 0) || msg.long_press)
        return true;

    if(msg.keys & (KEY_UP | KNOB_RIGHT))
    {
        ui_state.scan_dir = 1;
        _ui_scanHop(getTick(), sync_rtx);
    }
    else if(msg.keys & (KEY_DOWN | KNOB_LEFT))
    {
        ui_state.scan_dir = -1;
        _ui_scanHop(getTick(), sync_rtx);
    }
    else if((msg.keys & KEY_HASH) && ui_state.scan_stopped
            && (state.ui_screen == MAIN_MEM))
    {
        // Not this channel again: on to the next
        _ui_scanSkipKey();
        _ui_scanHop(getTick(), sync_rtx);
    }
    else if((msg.keys & KEY_ENTER) && ui_state.scan_stopped)
    {
        _ui_scanStop();
    }
    else
    {
        _ui_scanStopBack(sync_rtx);
    }
    return true;
}

#ifdef CONFIG_WEATHER
/*
 * Menu > Weather: the weather channels of the US and Canada. The radio is on
 * one of them as Dual-Watch has it on another frequency (state.watchHz), so
 * the channel in use stays as it is. It opens on the strongest.
 */

#ifdef CONFIG_ACARS
/* On each frequency of the scan */
#define ACARS_DWELL_MS 2500
#endif

/* On each to measure it: longer than a status update, and settled */
#define WEATHER_LOOK_MS 200

static void _ui_weatherFind(void)
{
    ui_state.weather_finding = true;
    ui_state.weather_ch = 0;
    ui_state.weather_tick = getTick();
}

static void _ui_weatherOpen(void)
{
#ifdef CONFIG_SCAN
    if (ui_state.scan_on)
        _ui_scanStop();
#endif
    memset(ui_state.weather_rssi, 0, sizeof(ui_state.weather_rssi));
    state.ui_screen = WEATHER;
    _ui_weatherFind();
}

/** Pictures, or one of the saved ones over it */
static bool _ui_onPictures(void)
{
#ifdef CONFIG_SAVED_PICTURES
    if (state.ui_screen == PICTURES_SAVED || state.ui_screen == PICTURE_VIEW)
        return true;
#endif
    return state.ui_screen == PICTURES;
}

/** On each status update */
static void _ui_weatherTick(long long now, bool *sync_rtx)
{
#ifdef CONFIG_FM_DATA
    const bool aprs = state.ui_screen == APRS_LIST
                   || state.ui_screen == APRS_DETAIL;
    const bool pager = state.ui_screen == PAGER_LIST
                    || state.ui_screen == PAGER_DETAIL;
    /* Also over the saved ones: what is being received goes on */
    const bool sstv = _ui_onPictures();
#ifdef CONFIG_ACARS
    const bool air = state.ui_screen == ACARS_LIST
                  || state.ui_screen == ACARS_DETAIL;
    /* On to the next frequency, but not in the middle of a message */
    if (air && ui_state.acars_scan) {
        if (!fmData_acarsReceiving()
            && (uint32_t)now - ui_state.acars_hop >= ACARS_DWELL_MS) {
            ui_state.acars_hop = (uint32_t)now;
            ui_state.acars_at =
                (uint8_t)((ui_state.acars_at + 1) % ACARS_PRESETS);
        }
    }
#else
    const bool air = false;
#endif
#ifdef CONFIG_FOX_HUNT
    const bool fox = state.ui_screen == FOX_HUNT;
#else
    const bool fox = false;
#endif
    fmData_want(aprs                           ? FM_DATA_APRS
                : pager                        ? FM_DATA_PAGER
                : air                          ? FM_DATA_ACARS
                : sstv                         ? FM_DATA_SSTV
                : state.ui_screen != WEATHER
                      || ui_state.weather_finding ? FM_DATA_NONE
                                               : FM_DATA_SAME);
    fmData_setQuiet(aprs    ? !ui_state.aprs_sound
                    : pager ? !ui_state.pager_sound
                    : sstv  ? !ui_state.sstv_sound
#ifdef CONFIG_ACARS
                    : air   ? !ui_state.acars_sound
#endif
                            : ui_state.weather_quiet);
    if (fmData_news() != ui_state.data_news) {
        ui_state.data_news = fmData_news();
        /* An alert lights the screen; packets come all the time */
        if (state.ui_screen == WEATHER)
            _ui_exitStandby(now);
    }
#ifndef CONFIG_FOX_HUNT
#define _ui_foxHz() 0u
#endif
    if (aprs || pager || sstv || air || fox) {
        const uint32_t on = aprs    ? aprs_hz(state.settings.aprsArea)
                            : pager ? _ui_pagerHz(&ui_state)
#ifdef CONFIG_ACARS
                            : air   ? _ui_acarsHz(&ui_state)
#endif
                            : sstv  ? _ui_sstvHz(&ui_state)
                                    : _ui_foxHz();
        if (!state.weather || state.watchHz != on || state.watchTxOk) {
            state.weather = true;
            state.watchHz = on;
            state.watchTxOk = false;
            *sync_rtx = true;
        }
        return;
    }
#endif
#ifdef CONFIG_SATELLITES
    if (state.ui_screen == SATELLITES || state.ui_screen == SATELLITE_VIEW) {
        uint32_t down;
        if (sats_tick(&down)) {
            if (!state.weather || state.watchHz != down || state.watchTxOk) {
                state.weather = true; /* FM, and it never transmits */
                state.watchHz = down;
                state.watchTxOk = false;
                *sync_rtx = true;
            }
            return;
        }
    }
#endif
    if (state.ui_screen != WEATHER) {
        if (state.weather) {
            state.weather = false; /* Dual-Watch's tick sets watchHz */
            *sync_rtx = true;
        }
        return;
    }
    const uint32_t hz = weather_hz(ui_state.weather_ch);
    if (!state.weather || state.watchHz != hz || state.watchTxOk) {
        state.weather = true;
        state.watchHz = hz;
        state.watchTxOk = false;
        ui_state.weather_tick = now;
        *sync_rtx = true;
        return;
    }
    if (now - ui_state.weather_tick < WEATHER_LOOK_MS)
        return;
    ui_state.weather_rssi[ui_state.weather_ch] = (int16_t)rtx_getRssi();
    if (!ui_state.weather_finding)
        return;
    if (++ui_state.weather_ch < WEATHER_CHANNELS)
        return;

    uint8_t best = 0;
    for (uint8_t i = 1; i < WEATHER_CHANNELS; i++)
        if (ui_state.weather_rssi[i] > ui_state.weather_rssi[best])
            best = i;
    ui_state.weather_ch = best;
    ui_state.weather_finding = false;
}

/** 1 to 7 and up / down pick one, green finds the strongest, red goes back */
static void _ui_weatherKey(kbd_msg_t msg)
{
    uint8_t ch = ui_state.weather_ch;

    if (msg.long_press || msg.keys == 0)
        return;
    if (msg.keys & KEY_ESC) {
        state.ui_screen = ui_state.last_main_state;
        return;
    }
    if (msg.keys & KEY_ENTER) {
        _ui_weatherFind();
        return;
    }
#ifdef CONFIG_FM_DATA
    if (msg.keys & KEY_HASH) {
        ui_state.weather_quiet = !ui_state.weather_quiet;
        return;
    }
    if (msg.keys & KEY_STAR) {
        fmData_dismiss();
        return;
    }
#endif
    if (msg.keys & (KEY_DOWN | KEY_RIGHT | KNOB_RIGHT))
        ch = (uint8_t)((ch + 1) % WEATHER_CHANNELS);
    else if (msg.keys & (KEY_UP | KEY_LEFT | KNOB_LEFT))
        ch = (uint8_t)((ch + WEATHER_CHANNELS - 1) % WEATHER_CHANNELS);
    else if (input_isNumberPressed(msg)
             && input_getPressedNumber(msg) >= 1
             && input_getPressedNumber(msg) <= WEATHER_CHANNELS)
        ch = (uint8_t)(input_getPressedNumber(msg) - 1);
    else
        return;
    ui_state.weather_finding = false;
    ui_state.weather_ch = ch;
}

#ifdef CONFIG_FM_DATA
/*
 * Menu > APRS: the stations heard on APRS's frequency, the last one first.
 * The radio is there as it is on a weather channel.
 */
static void _ui_aprsOpen(void)
{
#ifdef CONFIG_SCAN
    if (ui_state.scan_on)
        _ui_scanStop();
#endif
    ui_state.aprs_call[0] = '\0';
    state.ui_screen = APRS_LIST;
}

/** Up and down pick a station, left and right the frequency, # the speaker */
static void _ui_aprsKey(kbd_msg_t msg)
{
    const bool detail = state.ui_screen == APRS_DETAIL;
    uint8_t at = _ui_aprsIndex(&ui_state);
    struct aprsPacket p;

    if (msg.long_press || msg.keys == 0)
        return;
    if (msg.keys & KEY_ESC) {
        state.ui_screen = detail ? APRS_LIST : ui_state.last_main_state;
    } else if (msg.keys & KEY_ENTER) {
        if (!detail && fmData_station(at, &p, NULL)) {
            strcpy(ui_state.aprs_call, p.call);
            state.ui_screen = APRS_DETAIL;
        }
    } else if (msg.keys & KEY_HASH) {
        ui_state.aprs_sound = !ui_state.aprs_sound;
    } else if (msg.keys & (KEY_UP | KNOB_LEFT | KEY_DOWN | KNOB_RIGHT)) {
        if (msg.keys & (KEY_DOWN | KNOB_RIGHT))
            at++;
        else if (at > 0)
            at--;
        /* At the top it stays on whichever was heard last */
        if (at == 0 && !detail)
            ui_state.aprs_call[0] = '\0';
        else if (fmData_station(at, &p, NULL))
            strcpy(ui_state.aprs_call, p.call);
    } else if (!detail && (msg.keys & (KEY_LEFT | KEY_RIGHT))) {
        const uint8_t step = (msg.keys & KEY_RIGHT) ? 1 : APRS_AREAS - 1;
        state.settings.aprsArea =
            (uint8_t)((state.settings.aprsArea + step) % APRS_AREAS);
        ui_state.aprs_call[0] = '\0';
    }
}

/* Menu > Pagers: the messages heard, the last one first */
static void _ui_pagerOpen(void)
{
#ifdef CONFIG_SCAN
    if (ui_state.scan_on)
        _ui_scanStop();
#endif
    ui_state.pager_id = 0;
    state.ui_screen = PAGER_LIST;
}

/** Up and down pick a message, left and right the frequency, # the speaker */
static void _ui_pagerKey(kbd_msg_t msg)
{
    const bool detail = state.ui_screen == PAGER_DETAIL;
    uint8_t at = _ui_pagerIndex(&ui_state);
    struct pocsagPage p;
    uint16_t id;

    if (msg.long_press || msg.keys == 0)
        return;
    if (msg.keys & KEY_ESC) {
        state.ui_screen = detail ? PAGER_LIST : ui_state.last_main_state;
    } else if (msg.keys & KEY_ENTER) {
        if (!detail && fmData_page(at, &p, NULL, &id)) {
            ui_state.pager_id = id;
            state.ui_screen = PAGER_DETAIL;
        }
    } else if (msg.keys & KEY_HASH) {
        ui_state.pager_sound = !ui_state.pager_sound;
    } else if (msg.keys & (KEY_UP | KNOB_LEFT | KEY_DOWN | KNOB_RIGHT)) {
        if (msg.keys & (KEY_DOWN | KNOB_RIGHT))
            at++;
        else if (at > 0)
            at--;
        /* At the top it stays on whichever was heard last */
        if (at == 0 && !detail)
            ui_state.pager_id = 0;
        else if (fmData_page(at, &p, NULL, &id))
            ui_state.pager_id = id;
    } else if (!detail && (msg.keys & (KEY_LEFT | KEY_RIGHT))) {
        ui_state.pager_here = !ui_state.pager_here;
        ui_state.pager_id = 0;
    }
}

#ifdef CONFIG_ACARS
/* Menu > Aircraft: the messages heard, the last one first */
static void _ui_aircraftOpen(void)
{
#ifdef CONFIG_SCAN
    if (ui_state.scan_on)
        _ui_scanStop();
#endif
    ui_state.acars_id = 0;
    ui_state.acars_scan = false;
    ui_state.acars_at = state.settings.acarsAt < ACARS_PLACES
                            ? state.settings.acarsAt
                            : 0;
    state.ui_screen = ACARS_LIST;
}

/**
 * Up and down pick a message, or scroll one; left and right the frequency, or
 * the message; * the scan, # the speaker
 */
static void _ui_aircraftKey(kbd_msg_t msg)
{
    const bool detail = state.ui_screen == ACARS_DETAIL;
    uint8_t at = _ui_acarsIndex(&ui_state);
    const uint8_t was = at;
    struct acarsNote note;

    if (msg.long_press || msg.keys == 0)
        return;
    const bool up = msg.keys & (KEY_UP | KNOB_LEFT);
    const bool down = msg.keys & (KEY_DOWN | KNOB_RIGHT);
    const bool left = msg.keys & KEY_LEFT;
    const bool right = msg.keys & KEY_RIGHT;

    if (msg.keys & KEY_ESC) {
        state.ui_screen = detail ? ACARS_LIST : ui_state.last_main_state;
    } else if (msg.keys & KEY_ENTER) {
        if (!detail && fmData_aircraft(at, &note, NULL, 0, NULL, 0)) {
            ui_state.acars_id = note.id;
            ui_state.acars_line = 0;
            state.ui_screen = ACARS_DETAIL;
        }
    } else if (msg.keys & KEY_HASH) {
        ui_state.acars_sound = !ui_state.acars_sound;
    } else if (!detail && (msg.keys & KEY_STAR)) {
        ui_state.acars_scan = !ui_state.acars_scan;
        ui_state.acars_hop = (uint32_t)getTick();
        if (ui_state.acars_scan && ui_state.acars_at >= ACARS_PRESETS)
            ui_state.acars_at = 0;
        /* Off: stay where it is */
        if (!ui_state.acars_scan)
            state.settings.acarsAt = ui_state.acars_at;
    } else if (detail && (up || down)) {
        uint8_t shown;
        const uint8_t lines = _ui_acarsLines(&ui_state, &shown);
        if (down && ui_state.acars_line + shown < lines)
            ui_state.acars_line++;
        else if (up && ui_state.acars_line > 0)
            ui_state.acars_line--;
    } else if (!detail && (left || right)) {
        const uint8_t step = right ? 1 : ACARS_PLACES - 1;
        ui_state.acars_scan = false;
        ui_state.acars_at =
            (uint8_t)((ui_state.acars_at + step) % ACARS_PLACES);
        state.settings.acarsAt = ui_state.acars_at;
    } else if (up || down || left || right) {
        /* The next older, or newer, one */
        if (down || right)
            at++;
        else if (at > 0)
            at--;
        if (fmData_aircraft(at, &note, NULL, 0, NULL, 0)) {
            /* At the top of the list it stays on the last one heard */
            ui_state.acars_id = (at == 0 && !detail) ? 0 : note.id;
            if (at != was)
                ui_state.acars_line = 0;
        }
    }
}
#endif

#ifdef CONFIG_FM_SSTV
/* Menu > Pictures: SSTV, drawn as it comes in */
static void _ui_picturesOpen(void)
{
#ifdef CONFIG_SCAN
    if (ui_state.scan_on)
        _ui_scanStop();
#endif
    state.ui_screen = PICTURES;
}

/** Left and right pick the frequency, # the speaker, green saves */
static void _ui_picturesKey(kbd_msg_t msg)
{
#ifdef CONFIG_SAVED_PICTURES
    if (msg.long_press || msg.keys == 0)
        return;
    if (msg.keys & KEY_ENTER) {
        ui_state.sstv_save = 2;
        return;
    }
    if (msg.keys & KEY_STAR) {
        ui_state.menu_selected = 0;
        ui_state.sstv_star = false;
        state.ui_screen = PICTURES_SAVED;
        return;
    }
#endif
    if (msg.long_press || msg.keys == 0)
        return;
    if (msg.keys & KEY_ESC)
        state.ui_screen = ui_state.last_main_state;
    else if (msg.keys & KEY_HASH)
        ui_state.sstv_sound = !ui_state.sstv_sound;
    else if (msg.keys & KEY_RIGHT)
        ui_state.sstv_at = (uint8_t)((ui_state.sstv_at + 1) % SSTV_PLACES);
    else if (msg.keys & KEY_LEFT)
        ui_state.sstv_at =
            (uint8_t)((ui_state.sstv_at + SSTV_PLACES - 1) % SSTV_PLACES);
}

#ifdef CONFIG_SAVED_PICTURES
/** The saved ones: green views one, holding * deletes it */
static void _ui_savedPicturesKey(kbd_msg_t msg)
{
    const bool view = state.ui_screen == PICTURE_VIEW;
    const uint8_t total = pictures_count();
    struct pictureInfo info;

    if (msg.long_press) {
        /* Not the press that opened this screen */
        if ((msg.keys & KEY_STAR) && ui_state.sstv_star
            && pictures_info(ui_state.menu_selected, &info)
            && pictures_delete(info.slot)) {
            state.ui_screen = PICTURES_SAVED;
            _ui_keyNote("Deleted");
        }
        return;
    }
    if (msg.keys & KEY_STAR)
        ui_state.sstv_star = true;
    if (msg.keys & KEY_ESC)
        state.ui_screen = view ? PICTURES_SAVED : PICTURES;
#ifdef CONFIG_SSTV_TX
    /* The first of two presses: nothing is sent yet */
    else if ((msg.keys & KEY_ENTER) && view && total > 0) {
        sstvTx_open();
        state.ui_screen = PICTURE_SEND;
    }
#endif
    else if ((msg.keys & KEY_ENTER) && total > 0)
        state.ui_screen = PICTURE_VIEW;
    else if ((msg.keys & (KEY_UP | KEY_LEFT | KNOB_LEFT))
             && ui_state.menu_selected > 0)
        ui_state.menu_selected--;
    else if ((msg.keys & (KEY_DOWN | KEY_RIGHT | KNOB_RIGHT))
             && ui_state.menu_selected + 1 < total)
        ui_state.menu_selected++;
}
#endif

#ifdef CONFIG_SSTV_TX
/** Why the picture can't be sent as things are, NULL if it can. The radio's
 * own checks come on top, as for PTT */
static const char *_ui_sendWhyNot(void)
{
    const uint8_t n = state.settings.txTimeout;
    if (state.channel.mode != OPMODE_FM)
        return "Set the channel to FM first";
    if (state.channel.am)
        return "AM is receive only";
    if (state.channel.rx_only)
        return "Receive-only channel";
    if (state.settings.txOff)
        return "Transmit is turned off";
    if (!txBand_rated(state.channel.tx_frequency))
        return "No transmitting here";
    if (n != 0 && n <= n_tx_timeouts
        && tx_timeouts[n - 1] * 1000u <= sstvTx_ms(ui_state.sstv_mode) + 2000)
        return "TX timeout is too short";
    return NULL;
}

/** Left and right pick the mode, green sends, red stops or goes back */
static void _ui_sendPictureKey(kbd_msg_t msg)
{
    struct pictureInfo info;
    if (msg.long_press || msg.keys == 0)
        return;
    if (msg.keys & KEY_ESC) {
        if (sstvTx_sending())
            sstvTx_stop("Stopped");
        else
            state.ui_screen = PICTURE_VIEW;
        return;
    }
    if (sstvTx_sending())
        return;
    if (msg.keys & (KEY_LEFT | KEY_RIGHT | KNOB_LEFT | KNOB_RIGHT))
        ui_state.sstv_mode = !ui_state.sstv_mode;
    else if ((msg.keys & KEY_ENTER) && !platform_getPttStatus()
             && _ui_sendWhyNot() == NULL
             && pictures_info(ui_state.menu_selected, &info))
        sstvTx_start(info.slot, info.rows, ui_state.sstv_mode);
}

/** On each pass: a send ends with its screen, however it was left */
static void _ui_sendPictureTick(bool *sync_rtx)
{
    static const char *result;
    static uint8_t percent;
    if (state.ui_screen != PICTURE_SEND) {
        sstvTx_close();
        return;
    }
    /* Menus turn transmitting off: this screen may */
    if (state.txDisable && !macro_menu) {
        state.txDisable = false;
        *sync_rtx = true;
    }
    /* The main screen's channel, not the frequency pictures were received
     * on: what PTT would send on */
    if (!state.weather && state.watchHz != 0) {
        state.watchHz = 0;
        state.watchTxOk = false;
        *sync_rtx = true;
    }
    const uint8_t at = sstvTx_sending() ? sstvTx_percent() : 0;
    /* In steps: each redraw reads the whole picture again */
    if (at < percent || at >= percent + 3 || sstvTx_result() != result) {
        percent = at;
        result = sstvTx_result();
        if (!standby)
            redraw_needed = true;
    }
}
#endif
#endif
#endif
#endif

#ifdef CONFIG_SIDES
static bool _ui_dwActive(void);
static bool _ui_memNumberKeys(kbd_msg_t msg, bool *sync_rtx);
static bool _ui_vfoNumberKeys(kbd_msg_t msg, bool *sync_rtx);

static struct dualWatch secondWatch; /* As ui_state.dw, on the second */
static bool monitorHeld;
struct uiSides ui_sides;

static bool inAirband(uint32_t hz)
{
    return hz >= 108000000 && hz < 137000000;
}

/** Read a memory channel for B or C, by its place in the whole list */
static bool _ui_sideRead(int32_t idx, channel_t *ch)
{
    if (cps_readChannel(ch, (uint16_t)idx) == -1 || ch->mode != OPMODE_FM
        || !_ui_channel_valid(ch))
        return false;
#ifdef CONFIG_CHEDITS
    chedits_apply((uint16_t)idx, ch);
#endif
    return true;
}

/** Memory mode's zone put aside to count in another one's, 0 all channels.
 * Back with _ui_zoneBack() */
struct zoneKept {
    bool on;
    uint16_t bank;
};

static struct zoneKept _ui_zoneLook(uint8_t zone)
{
    const struct zoneKept kept = { state.bank_enabled, state.bank };
    state.bank_enabled = zone != 0;
    if (zone != 0)
        state.bank = (uint16_t)(zone - 1);
    return kept;
}

static void _ui_zoneBack(struct zoneKept kept)
{
    state.bank_enabled = kept.on;
    state.bank = kept.bank;
}

/** A place in the zone looked at, as one in the whole list */
static int32_t _ui_zoneToList(int32_t idx)
{
    return (state.bank_enabled && idx >= 0)
             ? cps_readBankData(state.bank, (uint16_t)idx) : idx;
}

/** The other way, -1 if it is not in it */
static int32_t _ui_listToZone(int32_t at)
{
    if (!state.bank_enabled || at < 0)
        return at;
    const int32_t n = _ui_scanChannelCount();
    for (int32_t i = 0; i < n; i++)
        if (cps_readBankData(state.bank, (uint16_t)i) == at)
            return i;
    return -1;
}

/** B and C as they are set: a memory channel, or a frequency, which has A's
 * width and power and no tones */
static void _ui_sidesLoad(bool *sync_rtx)
{
    static uint16_t loaded[2];
    static uint8_t zoneOf[2];
    static bool wasMain;
    /* In the menus a channel may have been changed */
    const bool main = state.ui_screen == MAIN_MEM
                   || state.ui_screen == MAIN_VFO;
    const bool again = main && !wasMain;
    wasMain = main;

    for (uint8_t i = 0; i < 2; i++) {
        channel_t *ch = &ui_sides.ch[i];
        const uint16_t want = state.settings.sideChannel[i];
        if (state.settings.sideZone[i] > chlist_zoneCount())
            state.settings.sideZone[i] = 0;
        if (want != 0) {
            if (want == loaded[i] && !again
                && zoneOf[i] == state.settings.sideZone[i])
                continue;
            channel_t read;
            if (_ui_sideRead(want - 1, &read)) {
                if (memcmp(ch, &read, sizeof(read)) != 0)
                    *sync_rtx = true;
                *ch = read;
                /* Its number in its zone, as A's */
                const struct zoneKept kept =
                    _ui_zoneLook(state.settings.sideZone[i]);
                int32_t at = _ui_listToZone(want - 1);
                if (at < 0) { /* Taken out of it */
                    state.settings.sideZone[i] = 0;
                    state.bank_enabled = false;
                    at = want - 1;
                }
                ui_sides.number[i] = _ui_numberInMode(at, OPMODE_FM);
                _ui_zoneBack(kept);
                zoneOf[i] = state.settings.sideZone[i];
                loaded[i] = want;
                continue;
            }
            state.settings.sideChannel[i] = 0; /* Deleted */
        }
        loaded[i] = 0;
        ui_sides.number[i] = 0;
        channel_t bare;
        memset(&bare, 0, sizeof(bare));
        bare.mode = OPMODE_FM;
        bare.bandwidth = state.channel.bandwidth;
        bare.power = state.channel.power;
        bare.rx_frequency = _ui_dwFreq(&state, (uint8_t)(i + 1));
        bare.tx_frequency = bare.rx_frequency;
        bare.am = inAirband(bare.rx_frequency);
        if (memcmp(ch, &bare, sizeof(bare)) != 0) {
            *ch = bare;
            *sync_rtx = true;
        }
    }
}

/** The memory channel after or before the one a side is on, or the nearest
 * to the one A was on last if it is on a frequency */
static bool _ui_sideStep(uint8_t side, int dir, bool *sync_rtx)
{
    const int32_t at = (int32_t)state.settings.sideChannel[side - 1] - 1;
    const struct zoneKept kept =
        _ui_zoneLook(state.settings.sideZone[side - 1]);
    int32_t from = _ui_listToZone(at);
    int32_t idx = _ui_zoneToList(_ui_memoryChannelOfMode(
        from < 0 ? 0 : from + dir, dir, OPMODE_FM));
    _ui_zoneBack(kept);
    if (idx < 0) {
        _ui_keyNote("No channels");
        return false;
    }
    state.settings.sideChannel[side - 1] = (uint16_t)(idx + 1);
    _ui_sidesLoad(sync_rtx);
    vp_announceChannelName(&ui_sides.ch[side - 1], ui_sides.number[side - 1],
                           vp_getVoiceLevelQueueFlags());
    return true;
}

static uint32_t _ui_sideHz(uint8_t side)
{
    return side == 0 ? state.channel.rx_frequency
                     : ui_sides.ch[side - 1].rx_frequency;
}

/**
 * Dual and Triple-Watch with two receivers: the picked side and those only
 * its receiver can have are on the first, taking turns if there is more than
 * one; the others are on the second, likewise.
 */
static void _ui_sidesTick(long long now, bool *sync_rtx)
{
    if (state.settings.dwEnabled)
        _ui_sidesLoad(sync_rtx);
    if (!monitorHeld)
        state.secondSql = state.settings.sqlLevel;

    const uint8_t sides = _ui_dwSides(&state);
    const bool main = state.ui_screen == MAIN_MEM
                   || state.ui_screen == MAIN_VFO;
    const bool usable = sides > 1 && state.channel.mode == OPMODE_FM
                     && !ui_state.scan_on
                     && _ui_freq_check_limits(_ui_sideHz(1))
                     && (sides < 3 || _ui_freq_check_limits(_ui_sideHz(2)));
    const bool tx = platform_getPttStatus()
                 || rtx_getCurrentStatus().opStatus == TX;
    if ((!usable && !tx) || state.dwSide >= sides)
        state.dwSide = 0;

    uint8_t first[3], second[3], nFirst = 0, nSecond = 0;
    for (uint8_t i = 0; i < sides; i++) {
        const uint8_t side = (uint8_t)((state.dwSide + i) % sides);
        if (usable
            && radio_together(_ui_sideHz(state.dwSide), _ui_sideHz(side)))
            second[nSecond++] = side;
        /* The same frequency twice: nothing to look at */
        else if (i == 0
                 || (usable && _ui_sideHz(side) != _ui_sideHz(state.dwSide)))
            first[nFirst++] = side;
    }

    const bool hop = usable && main && !macro_menu;
    const uint8_t other =
        multiWatch_tick(&ui_state.dw, now, (uint8_t)(nFirst - 1), hop, tx,
                        rtx_rxSquelchOpen());
    const uint8_t tuned = first[other < nFirst ? other : 0];
    const uint32_t want = tuned == 0 ? 0 : _ui_sideHz(tuned);
    const bool txOk = tuned != 0
                   && (other == 0 || ui_state.dw.phase == DW_HOLD);
    uint8_t also = SIDE_NONE;
    if (nSecond != 0) {
        const uint8_t k =
            multiWatch_tick(&secondWatch, now, (uint8_t)(nSecond - 1), hop,
                            false, rtx_secondOpen(NULL));
        also = second[k < nSecond ? k : 0];
    }

    bool others = false; /* Another screen has the radio */
#if defined(CONFIG_SPECTRUM) && defined(CONFIG_UI_TALL)
    others = others || ui_state.spec_listen;
#endif
#ifdef CONFIG_WEATHER
    others = others || state.ui_screen == WEATHER || state.ui_screen == APRS_LIST
          || state.ui_screen == APRS_DETAIL || state.ui_screen == PAGER_LIST
          || state.ui_screen == PAGER_DETAIL || _ui_onPictures();
#ifdef CONFIG_SSTV_TX
    others = others || state.ui_screen == PICTURE_SEND;
#endif
#ifdef CONFIG_SATELLITES
    others = others || state.ui_screen == SATELLITE_VIEW;
#endif
#endif
#ifdef CONFIG_ACARS
    others = others || state.ui_screen == ACARS_LIST
          || state.ui_screen == ACARS_DETAIL;
#endif
#ifdef CONFIG_FOX_HUNT
    others = others || state.ui_screen == FOX_HUNT;
#endif
    if (others)
        also = SIDE_NONE;
    if (state.sideSecond != also) {
        state.sideSecond = also;
        *sync_rtx = true;
    }
    if (others)
        return;
    if (want != state.watchHz || txOk != state.watchTxOk
        || tuned != state.sideTuned) {
        state.watchHz = want;
        state.watchTxOk = txOk;
        state.sideTuned = tuned;
        *sync_rtx = true;
    }
}

/** VFO or memory mode for B or C, if it is picked. @return true if it was */
static bool _ui_sideToggle(bool *sync_rtx)
{
    const uint8_t side = state.dwSide;
    if (side == 0 || !_ui_dwActive())
        return false;
    if (state.settings.sideChannel[side - 1] == 0) {
        _ui_sideStep(side, 1, sync_rtx);
    } else {
        /* The frequency it was on before */
        state.settings.sideChannel[side - 1] = 0;
        _ui_sidesLoad(sync_rtx);
    }
    *sync_rtx = true;
    return true;
}

#ifdef CONFIG_MEMZONE
/** Left and right in memory mode: the next zone with a channel, for the side
 * picked. All channels is one of them */
static bool _ui_zoneArrows(kbd_msg_t msg, bool *sync_rtx)
{
    static char note[24];
    if (!(msg.keys & (KEY_LEFT | KEY_RIGHT))
        || (msg.keys & ~(KEY_LEFT | KEY_RIGHT)))
        return false;
    const bool watch = _ui_dwActive();
    const uint8_t side = watch ? state.dwSide : 0;
    if (msg.long_press
        || (side == 0 ? state.ui_screen != MAIN_MEM
                      : state.settings.sideChannel[side - 1] == 0))
        return true;

    const int n = (int)chlist_zoneCount() + 1;
    if (n == 1) {
        _ui_keyNote("No zones: Menu > Zones");
        return true;
    }
    const int dir = (msg.keys & KEY_RIGHT) ? 1 : n - 1;
    const int from = side != 0          ? state.settings.sideZone[side - 1]
                   : state.bank_enabled ? state.bank + 1
                                        : 0;
    for (int i = 1; i < n; i++) {
        const uint8_t zone = (uint8_t)((from + dir * i) % n);
        const struct zoneKept kept = _ui_zoneLook(zone);
        /* Only FM is watched with others */
        const int32_t idx =
            watch                        ? _ui_memoryChannelOfMode(0, 1,
                                                                   OPMODE_FM)
            : _ui_scanChannelCount() > 0 ? 0
                                         : -1;
        const int32_t at = _ui_zoneToList(idx);
        const char *name = zone != 0 ? chlist_zoneName(zone - 1u)
                                     : "All channels";
        if (side != 0 || idx < 0)
            _ui_zoneBack(kept);
        if (idx < 0)
            continue;
        if (side != 0) {
            state.settings.sideZone[side - 1] = zone;
            /* Of all channels, the one it is on */
            if (zone != 0)
                state.settings.sideChannel[side - 1] = (uint16_t)(at + 1);
            _ui_sidesLoad(sync_rtx);
        } else {
            const int32_t same =
                zone == 0 ? cps_readBankData(kept.bank,
                                             (uint16_t)state.channel_index)
                          : -1;
            if (_ui_fsm_loadChannel((int16_t)(same >= 0 ? same : idx),
                                    sync_rtx) == -1) {
                _ui_zoneBack(kept);
                continue;
            }
        }
        snprintf(note, sizeof(note), "%s", name != NULL ? name : "");
        vp_flush();
        vp_queueString(note, vpAnnounceCommonSymbols);
        vp_play();
        return true;
    }
    return true;
}
#endif

/** Up, down and the digits for B or C, if it is picked */
static bool _ui_sideKeys(kbd_msg_t msg, bool *sync_rtx)
{
    const uint8_t side = state.dwSide;
    if (_ui_zoneArrows(msg, sync_rtx))
        return true;
    if (side == 0 || !_ui_dwActive())
        return false;
    const bool channel = state.settings.sideChannel[side - 1] != 0;
    if (channel ? _ui_memNumberKeys(msg, sync_rtx)
                : _ui_vfoNumberKeys(msg, sync_rtx))
        return true;
    const bool up = msg.keys & (KEY_UP | KNOB_RIGHT);
    if (!up && !(msg.keys & (KEY_DOWN | KNOB_LEFT)))
        return false;
    if (channel) {
        _ui_sideStep(side, up ? 1 : -1, sync_rtx);
        return true;
    }
    const freq_t step = freq_steps[state.step_index];
    const freq_t hz = _ui_dwFreq(&state, side) + (up ? step : -step);
    if (_ui_freq_check_limits(hz))
        _ui_dwSetFreq(side, hz);
    return true;
}
#endif

/**
 * Dual-Watch, on each status update (core/scan_watch.h): in FM on the main
 * screens, not scanning, now and then a look at Settings > Radio > Watch
 * freq; the radio stays there while something is heard. The channel shown
 * stays the same: the frequency goes to rtx as state.watchHz.
 */
static void _ui_dualWatchTick(long long now, bool *sync_rtx)
{
#ifdef CONFIG_SIDES
    _ui_sidesTick(now, sync_rtx);
#else
    const uint8_t sides = _ui_dwSides(&state);
    bool main = (state.ui_screen == MAIN_MEM) || (state.ui_screen == MAIN_VFO);
    bool usable = (sides > 1) && (state.channel.mode == OPMODE_FM)
                  && !ui_state.scan_on
                  && _ui_freq_check_limits(state.settings.dwFreq)
                  && ((sides < 3)
                      || _ui_freq_check_limits(state.settings.twFreq));
    bool tx = platform_getPttStatus()
           || (rtx_getCurrentStatus().opStatus == TX);
    if ((!usable && !tx) || (state.dwSide >= sides))
        state.dwSide = 0;

    /* A and B the same (as at first): nothing to look at */
    bool on = usable && main && !macro_menu
           && ((sides > 2)
               || (state.settings.dwFreq != state.channel.rx_frequency));
    uint8_t other = multiWatch_tick(&ui_state.dw, now, (uint8_t)(sides - 1),
                                    on, tx, rtx_rxSquelchOpen());

    /* Stay on the main side, and look at the others now and then; transmit
     * on whichever side is tuned */
    uint8_t tuned = (uint8_t)((state.dwSide + other) % sides);
    uint32_t want = _ui_dwFreq(&state, tuned);
    bool txOk = (tuned != 0)
             && ((other == 0) || (ui_state.dw.phase == DW_HOLD));

#if defined(CONFIG_SPECTRUM) && defined(CONFIG_UI_TALL)
    if(ui_state.spec_listen)
        return; /* _ui_spectrumTick() has the radio */
#endif
#ifdef CONFIG_WEATHER
    if(state.ui_screen == WEATHER || state.ui_screen == APRS_LIST
       || state.ui_screen == APRS_DETAIL || state.ui_screen == PAGER_LIST
       || state.ui_screen == PAGER_DETAIL || _ui_onPictures()
       || state.ui_screen == SATELLITE_VIEW)
        return; /* _ui_weatherTick() has it */
#ifdef CONFIG_ACARS
    if(state.ui_screen == ACARS_LIST || state.ui_screen == ACARS_DETAIL)
        return;
#endif
#endif
#ifdef CONFIG_FOX_HUNT
    if(state.ui_screen == FOX_HUNT)
        return;
#endif
    if((want != state.watchHz) || (txOk != state.watchTxOk))
    {
        state.watchHz = want;
        state.watchTxOk = txOk;
        *sync_rtx = true;
    }
#endif
}

/**
 * The scan is over once out of the main screens, out of the modes scanned
 * (side key + 5) or transmitting (PTT or VOX).
 *
 * @return true if it is on.
 */
static bool _ui_scanGoing(void)
{
    if(!ui_state.scan_on)
        return false;

    bool main = (state.ui_screen == MAIN_MEM) || (state.ui_screen == MAIN_VFO);
    bool tx = platform_getPttStatus()
           || (rtx_getCurrentStatus().opStatus == TX);
    if(!main || !_ui_scanModeOk(state.channel.mode) || tx)
    {
        _ui_scanStop();
        return false;
    }
    return true;
}

#ifdef CONFIG_SCAN_LOOK
/**
 * On each pass of the UI (25 ms), between the status updates too: the batch
 * looked at is done, receive the channel with a signal or look at the next.
 */
static void _ui_scanLookTick(bool *sync_rtx)
{
    int hit;
    if(!ui_state.scan_looking || !_ui_scanGoing())
        return;

    long long now = getTick();
    if(!scanLook_result(&hit))
    {
        if(state.ui_screen != MAIN_MEM)
            _ui_scanLookShow(now, sync_rtx);
        return;
    }
    if(hit >= 0)
    {
        uint8_t mode = state.channel.mode;
        scanLook_stop();
        if(state.ui_screen == MAIN_MEM)
            _ui_scanLookGo((unsigned)hit, sync_rtx);
        else
        {
            scanLeft = scanLook_sweepHit();
            _ui_scanTuneVfo(scanLeft, sync_rtx);
        }
        ui_state.scan_looking = false;
        ui_state.scan_hit = true;
        ui_state.scan_switched = (state.channel.mode != mode);
        ui_state.scan_opens = 0;
        ui_state.scan_tick = now;
        ui_state.scan_carrier = now;
        return;
    }

    scanMissed = -1;
    scanLookPos = scanLookAt[scanLookN - 1];
    _ui_scanLookShow(now, sync_rtx);
    if(!_ui_scanLookPost(false))
        _ui_scanHop(now, sync_rtx);
}
#endif

/**
 * On each status update: hop on, stop on a signal, or go on after one.
 */
static void _ui_scanTick(long long now, bool *sync_rtx)
{
    if(!_ui_scanGoing())
        return;
#ifdef CONFIG_SCAN_LOOK
    if(ui_state.scan_looking)
        return;
#endif

    bool fm = (state.channel.mode == OPMODE_FM);
    bool open = _ui_scanHeard();

    if(ui_state.scan_stopped)
    {
        if(open)
            ui_state.scan_heard = now;

        bool resume = false;
        if(state.settings.scanResume == SCAN_RESUME_TIME)
            resume = (now - ui_state.scan_tick) >= SCAN_TIME_MS;
        else
            resume = (now - ui_state.scan_heard) >= SCAN_CARRIER_MS;
        if(resume)
            _ui_scanHop(now, sync_rtx);
        return;
    }

    long long since = now - ui_state.scan_tick;
    long long settle = SCAN_SETTLE_MS, extra = 0;
    #ifdef CONFIG_SCAN_LOOK
    if(ui_state.scan_hit)
    {
        settle = SCAN_HIT_SETTLE_MS;
        extra = SCAN_HIT_EXTRA_MS;
    }
    #endif
    if(ui_state.scan_switched)
        settle = SCAN_SWITCH_SETTLE_MS;
    if(since < settle)
        return;

    if(open)
    {
        // A digital call is decoded: no need to see it twice
        if(fm && (++ui_state.scan_opens < SCAN_OPENS))
            return;
        if(state.ui_screen != MAIN_MEM)
            scanFound_stop(&ui_state.found, state.channel.rx_frequency,
                           state.channel.mode, now);
        if(state.settings.scanResume == SCAN_RESUME_STOP)
        {
            _ui_scanStop();
            return;
        }
        ui_state.scan_stopped = true;
        ui_state.scan_tick = now;
        ui_state.scan_heard = now;
        return;
    }
    ui_state.scan_opens = 0;

    // A carrier, but the tone squelch is still closed: wait a little for
    // the tone, unless it is someone else's
    rssi_t rssi = rtx_getRssi();
    if(fm && state.channel.fm.rxToneEn && (rssi > _ui_scanSquelch() + 1)
       && (since < SCAN_TONE_MS + extra))
        return;

    // A carrier on a digital channel: wait a little for a call to be
    // decoded there; none, go on at once
    if(!fm)
    {
        bool carrier = rssi > _ui_scanCarrier();
        long long wait = extra
                       + ((state.channel.mode == OPMODE_DMR) ? SCAN_DMR_MS
                                                             : SCAN_DIGITAL_MS);
        if(ui_state.scan_switched)
            wait += SCAN_SWITCH_SETTLE_MS;
        #ifdef SCAN_DMR_LOCKED_MS
        // DMR it is: who calls is spread over four bursts, 360 ms, and may
        // have to be heard from its start
        if((state.channel.mode == OPMODE_DMR) && (since >= wait))
        {
            struct dmrStatus ds;
            dmr_getStatus(&ds);
            if(ds.locked && (ds.tunedHz == state.channel.rx_frequency))
                wait += SCAN_DMR_LOCKED_MS;
        }
        #endif
        #ifdef SCAN_DSTAR_MS
        // Joined late, a call shows in its slow data first
        if(state.channel.mode == OPMODE_DSTAR)
            wait = extra + SCAN_DSTAR_MS;
        #endif
        #ifdef CONFIG_SCAN_LOOK
        // DMR comes in bursts, and the look saw one: this reading may be
        // between two
        if(carrier)
            ui_state.scan_carrier = now;
        else if(ui_state.scan_hit && (state.channel.mode == OPMODE_DMR))
        {
            long long seen = ui_state.scan_carrier;
            if(seen < ui_state.scan_tick + settle)
                seen = ui_state.scan_tick + settle;
            carrier = (now - seen) < SCAN_TDMA_QUIET_MS;
        }
        #endif
        if(carrier && (since < wait))
            return;
        #ifdef CONFIG_SCAN_LOOK
        if(ui_state.scan_hit && (state.ui_screen == MAIN_MEM))
            scanMissed = state.channel_index;
        else if(ui_state.scan_hit)
        {
            scanNoCall[scanNoCallAt].hz = state.channel.rx_frequency;
            scanNoCall[scanNoCallAt].until = now
                + ((scanLook_sweepLevel() > SCAN_NEAR_DBM)
                       ? SCAN_NO_CALL_NEAR_MS : SCAN_NO_CALL_MS);
            scanNoCallAt = (uint8_t)((scanNoCallAt + 1) % SCAN_SWEEP_SKIPS);
        }
        #endif
    }

    _ui_scanGoOn(now, sync_rtx);
}
#endif

#ifdef CONFIG_SPECTRUM
/* In ui_modes.c */
extern void _ui_drawSpectrum(ui_state_t *ui_state);

#ifdef RX_WIDE_MIN_HZ
#define SPECTRUM_MIN_HZ RX_WIDE_MIN_HZ
#else
#define SPECTRUM_MIN_HZ 136000000u
#endif
#ifdef CONFIG_RX_EXTRA_MAX_HZ
#define SPECTRUM_MAX_HZ ((uint32_t)CONFIG_RX_EXTRA_MAX_HZ)
#else
#define SPECTRUM_MAX_HZ 600000000u
#endif

static void _ui_spectrumView(void)
{
    uint32_t half = _ui_spectrumStep(ui_state.spec_zoom) * (SPECTRUM_BINS / 2);

    if(ui_state.spec_center < SPECTRUM_MIN_HZ + half)
        ui_state.spec_center = SPECTRUM_MIN_HZ + half;
    if(ui_state.spec_center > SPECTRUM_MAX_HZ - half)
        ui_state.spec_center = SPECTRUM_MAX_HZ - half;
    spectrum_setView(ui_state.spec_center,
                     _ui_spectrumStep(ui_state.spec_zoom));
}

/**
 * Side key + 0 in FM, on the main screens: the spectrum view, around the
 * frequency in use.
 */
static void _ui_spectrumOpen(void)
{
    if(_ui_zoneLocked("No spectrum view in zone"))
        return;
    ui_state.last_main_state = state.ui_screen;
    ui_state.spec_center = state.channel.rx_frequency;
    ui_state.spec_zoom = SPECTRUM_ZOOM_START;
    _ui_specWfClear();
    ui_state.spec_digits[0] = '\0';
#ifdef CONFIG_UI_TALL
    ui_state.spec_marker = SPECTRUM_BINS / 2;
    ui_state.spec_listen = false;
#endif
    _ui_spectrumView();
    spectrum_start(ui_state.spec_center,
                   _ui_spectrumStep(ui_state.spec_zoom));
    state.ui_screen = SPECTRUM;
}

/**
 * Green in the spectrum view: the VFO to the strongest signal.
 */
static void _ui_spectrumTune(bool *sync_rtx)
{
#ifdef CONFIG_UI_TALL
    freq_t hz = _ui_spectrumMarkerHz(&ui_state);
#else
    struct spectrumSweep s;
    spectrum_get(&s);
    int peak = _ui_spectrumPeak(&s);
    if(peak < 0)
        return;

    freq_t hz = spectrum_binHz(s.center, s.step, (unsigned)peak);
#endif
    if(!_ui_freq_check_limits(hz))
        return;

    if(ui_state.last_main_state == MAIN_MEM)
        state.channel = state.vfo_channel;
    freq_t from = state.channel.rx_frequency;
    state.channel.mode = OPMODE_FM;
    state.channel.rx_frequency = hz;
    state.channel.tx_frequency = hz;
    airBand_follow(&state.channel, from);
    state.vfo_channel = state.channel;
    state.ui_screen = MAIN_VFO;
    *sync_rtx = true;
}

/**
 * The frequency typed in the spectrum view, MHz digits first (462700 is
 * 462.700 MHz): the view goes there.
 */
static void _ui_spectrumTyped(void)
{
    const char *d = ui_state.spec_digits;
    size_t n = strlen(d);
    if(n == 0)
        return;
    uint32_t hz = 0;
    // Three MHz digits, then 100 kHz down to 10 Hz
    static const uint32_t place[8] = {
        100000000u, 10000000u, 1000000u, 100000u, 10000u, 1000u, 100u, 10u,
    };
    for(size_t i = 0; i < n && i < 8; i++)
        hz += (uint32_t)(d[i] - '0') * place[i];
    ui_state.spec_digits[0] = '\0';
    ui_state.spec_center = hz;
    _ui_spectrumView();
}

#ifdef CONFIG_UI_TALL
/** Listen on the marker, or sweep again (_ui_spectrumTick() retunes) */
static void _ui_spectrumListen(bool on)
{
    ui_state.spec_listen = on;
    if(on)
        spectrum_stop();
    else
        spectrum_start(ui_state.spec_center,
                       _ui_spectrumStep(ui_state.spec_zoom));
}

/**
 * On each status update: while listening from the spectrum view, the radio
 * is on the marker, as Dual-Watch has it on another frequency.
 */
static void _ui_spectrumTick(bool *sync_rtx)
{
    if(state.ui_screen != SPECTRUM)
        ui_state.spec_listen = false;
    if(!ui_state.spec_listen)
        return;
    uint32_t hz = _ui_spectrumMarkerHz(&ui_state);
    if((state.watchHz != hz) || state.watchTxOk)
    {
        state.watchHz = hz;
        state.watchTxOk = false;
        *sync_rtx = true;
    }
}

/** The marker by a point; at an edge the view moves on under it */
static void _ui_spectrumMark(int dir)
{
    const int quarter = SPECTRUM_BINS / 4;
    int m = ui_state.spec_marker + dir;
    if((m < 0) || (m >= SPECTRUM_BINS))
    {
        const uint32_t was = ui_state.spec_center;
        ui_state.spec_center += (uint32_t)(dir * quarter)
                              * _ui_spectrumStep(ui_state.spec_zoom);
        _ui_spectrumView();
        if(ui_state.spec_center == was)
            return; /* The end of what the radio receives */
        m -= dir * quarter;
    }
    ui_state.spec_marker = (uint8_t)m;
}
#endif

/**
 * Keys of the spectrum view: up and down move it a quarter of its width,
 * * and # zoom in and out, the numbers type a frequency to look at (green
 * goes there, red clears it), green tunes the VFO to the strongest signal,
 * red goes back.
 *
 * On a tall screen there is a marker: left, right and the knob move it, up
 * and down the view; green tunes to it, the lower side key listens to it and
 * back, A/B/C puts it on the strongest signal.
 */
static void _ui_spectrumKey(kbd_msg_t msg, bool *sync_rtx)
{
    uint32_t quarter = _ui_spectrumStep(ui_state.spec_zoom)
                     * (SPECTRUM_BINS / 4);

    if(msg.keys == 0)
        return;

    // A frequency typed: the digits, green goes there, red clears them
    if(!msg.long_press && input_isNumberPressed(msg))
    {
        size_t n = strlen(ui_state.spec_digits);
        if(n + 1 < sizeof(ui_state.spec_digits))
        {
            ui_state.spec_digits[n] = (char)('0' + input_getPressedNumber(msg));
            ui_state.spec_digits[n + 1] = '\0';
        }
        if(strlen(ui_state.spec_digits) == 8)
            _ui_spectrumTyped();
        return;
    }
    if(ui_state.spec_digits[0] != '\0')
    {
        if(msg.keys & KEY_ENTER)
            _ui_spectrumTyped();
        else if(msg.keys & KEY_ESC)
            ui_state.spec_digits[0] = '\0';
        return;
    }

#ifdef CONFIG_UI_TALL
    if(msg.keys & (KEY_LEFT | KNOB_LEFT))
    {
        _ui_spectrumMark(-1);
        return;
    }
    if(msg.keys & (KEY_RIGHT | KNOB_RIGHT))
    {
        _ui_spectrumMark(1);
        return;
    }
    if(!msg.long_press && (msg.keys & KEY_F2))
    {
        _ui_spectrumListen(!ui_state.spec_listen);
        return;
    }
    if(!msg.long_press && (msg.keys & KEY_F1))
    {
        struct spectrumSweep s;
        spectrum_get(&s);
        int peak = _ui_spectrumPeak(&s);
        if((peak >= 0) && (s.center == ui_state.spec_center)
           && (s.step == _ui_spectrumStep(ui_state.spec_zoom)))
            ui_state.spec_marker = (uint8_t)peak;
        return;
    }
#endif

    if(msg.keys & (KEY_UP | KNOB_RIGHT))
    {
        ui_state.spec_center += quarter;
        _ui_spectrumView();
    }
    else if(msg.keys & (KEY_DOWN | KNOB_LEFT))
    {
        ui_state.spec_center -= quarter;
        _ui_spectrumView();
    }
    else if(msg.long_press)
    {
        // Nothing held does more
    }
    else if(msg.keys & KEY_STAR)
    {
        if(ui_state.spec_zoom > 0)
            ui_state.spec_zoom--;
        _ui_spectrumView();
    }
    else if(msg.keys & KEY_HASH)
    {
        if(ui_state.spec_zoom + 1 < SPECTRUM_ZOOMS)
            ui_state.spec_zoom++;
        _ui_spectrumView();
    }
    else if(msg.keys & KEY_ENTER)
    {
        _ui_spectrumTune(sync_rtx);
        if(state.ui_screen != SPECTRUM)
            spectrum_stop();
    }
    else if(msg.keys & KEY_ESC)
    {
        spectrum_stop();
        state.ui_screen = ui_state.last_main_state;
    }
}
#endif

static void _ui_menuBack(uint8_t prev_state);

#ifdef CONFIG_TETRA
/** Leave the calls list: to the menu or the main screen it came from */
static void _ui_callsLeave(void)
{
    if(ui_state.calls_from_menu)
    {
#ifdef UI_CALL_HISTORY
        // Back to Menu > Saved calls, on the mode's row
        state.ui_screen = CALLS_MENU;
        ui_state.menu_selected = 0;
        for(uint8_t m = 0; m < HISTORY_MODES; m++)
            if(callsMenuModes[m] == _ui_callListModeGet())
                ui_state.menu_selected = m;
#else
        _ui_menuBack(MENU_TOP);
#endif
    }
    else
        state.ui_screen = ui_state.last_main_state;
}

#ifdef CONFIG_TETRA_CALLREC
/** @return the saved call playing, 0 if none */
static uint32_t _ui_callPlaying(void)
{
    uint32_t seq = 0;
    uint16_t played, length;
    return tetraCallRec_playing(&seq, &played, &length) ? seq : 0;
}
#endif

/**
 * Keys of the calls list: up / down select, green shows one in detail,
 * red or 0 goes back (red first stops a saved call playing).
 */
static void _ui_callsKey(kbd_msg_t msg)
{
    if(msg.long_press)
        return;

    uint16_t count = _ui_callTrack(&ui_state);
#ifdef UI_CALL_HISTORY
    // * and # (or left and right): the other modes' calls
    if(msg.keys & (KEY_STAR | KEY_HASH | KEY_LEFT | KEY_RIGHT))
    {
        int dir = (msg.keys & (KEY_HASH | KEY_RIGHT)) ? 1 : -1;
        if(_ui_callListModeGet() != OPMODE_NONE)
            _ui_callListMode(_ui_historyNeighbour(_ui_callListModeGet(), dir));
        ui_state.menu_selected = 0;
        return;
    }
#endif
    if(msg.keys & (KEY_UP | KNOB_LEFT))
    {
        if(ui_state.menu_selected > 0)
            ui_state.menu_selected--;
    }
    else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
    {
        if(ui_state.menu_selected + 1 < count)
            ui_state.menu_selected++;
    }
    else if(msg.keys & KEY_ENTER)
    {
        if(ui_state.menu_selected < count)
        {
            ui_state.saved_delete_armed = false;
            state.ui_screen = TETRA_RECENT_DETAIL;
        }
    }
    else if(msg.keys & (KEY_ESC | KEY_0))
    {
        #ifdef CONFIG_TETRA_CALLREC
        if((msg.keys & KEY_ESC) && _ui_callPlaying() != 0)
        {
            tetraCallRec_stop();
            return;
        }
        #endif
        _ui_callsLeave();
    }
}

/** Hold the talkgroup (or radio) of a call, back on the main screen */
static void _ui_callHold(const struct uiCall *c)
{
    if(c->mode != OPMODE_TETRA)
        return;
    uint32_t ssi = (c->dst != 0) ? c->dst : c->src;
    if(ssi != 0)
        tetraIds_hold(ssi);
    state.ui_screen = ui_state.calls_from_menu ? MAIN_VFO
                                               : ui_state.last_main_state;
}

/**
 * Keys of one call in detail. Green, when let go: plays a saved call (on
 * the one playing: stops), else holds its talkgroup. Held twice: deletes
 * the recording. # holds the talkgroup. Red stops it playing, else goes
 * back to the list.
 */
static void _ui_callDetailKey(kbd_msg_t msg)
{
    static bool greenHeld;
    struct uiCall c;

    _ui_callTrack(&ui_state);
    if(!_ui_callAt(ui_state.menu_selected, &c))
    {
        greenHeld = false;
        if(msg.keys & KEY_ESC)
            state.ui_screen = TETRA_RECENT;
        return;
    }

    #ifdef CONFIG_TETRA_CALLREC
    uint32_t seq = _ui_callPlaying();
    #endif

    if(greenHeld && (msg.keys & KEY_ENTER) == 0)
    {
        greenHeld = false;
        ui_state.saved_delete_armed = false;
        #ifdef CONFIG_TETRA_CALLREC
        if(c.saved)
        {
            if(seq == c.seq)
                tetraCallRec_stop();
            else
                tetraCallRec_play(c.seq);
        }
        else
        #endif
        _ui_callHold(&c);
        if(msg.keys == 0)
            return;
    }

    if(msg.long_press)
    {
        #ifdef CONFIG_TETRA_CALLREC
        if(greenHeld && (msg.keys & KEY_ENTER) && c.saved)
        {
            if(!ui_state.saved_delete_armed)
            {
                ui_state.saved_delete_armed = true;
            }
            else
            {
                if(seq == c.seq)
                    tetraCallRec_stop();
                callStore_delete(c.seq);
                ui_state.saved_delete_armed = false;
                state.ui_screen = TETRA_RECENT;
            }
        }
        #endif
        greenHeld = false;
        return;
    }

    if(msg.keys & KEY_ENTER)
    {
        greenHeld = true;
    }
    else if(msg.keys & KEY_HASH)
    {
        ui_state.saved_delete_armed = false;
        _ui_callHold(&c);
    }
    else if(msg.keys & KEY_ESC)
    {
        ui_state.saved_delete_armed = false;
        #ifdef CONFIG_TETRA_CALLREC
        if(seq != 0)
        {
            tetraCallRec_stop();
            return;
        }
        #endif
        state.ui_screen = TETRA_RECENT;
    }
}
#endif

#ifdef CONFIG_DTMF
/**
 * Keypad keys while transmitting in FM: their DTMF tones, for as long as
 * they are held. # is 1750 Hz instead with Settings > FM > # in TX.
 *
 * @return true if the key was used.
 */
static bool _ui_dtmfKey(kbd_msg_t msg)
{
    bool tx = (state.channel.mode == OPMODE_FM)
           && (rtx_getCurrentStatus().opStatus == TX);
    bool held = dtmf_current() != 0;

    if (!tx) {
        if (held)
            dtmf_key(0);
        return false;
    }

    char key = 0;
    keyboard_t number = msg.keys & KBD_NUM_MASK;
    if (number != 0 && msg.keys == number && (number & (number - 1)) == 0)
        key = (char)('0' + __builtin_ctz(number));
    else if (msg.keys == KEY_STAR)
        key = '*';
    else if (msg.keys == KEY_HASH)
        key = state.settings.txHash1750 ? DTMF_KEY_1750 : '#';

    if (key != 0) {
        dtmf_key(key);
        return true;
    }
    if (held && (msg.keys & (KBD_NUM_MASK | KEY_STAR | KEY_HASH)) == 0) {
        dtmf_key(0);
        return msg.keys == 0;
    }
    return false;
}
#endif

/* In ui_modes.c */
extern void _ui_drawReplay(void);
#ifdef CONFIG_REPLAY_COMPACT
extern void _ui_drawReplayList(ui_state_t *ui_state);
#endif
extern long long replayNothingUntil;
extern const char *keyNoteText;
extern long long keyNoteUntil;

/** A key's result in words, on the top banner for two seconds */
static void _ui_keyNote(const char *text)
{
    keyNoteText = text;
    keyNoteUntil = getTick() + 2000;
}

#ifdef CONFIG_FAST_COPY
/*
 * FM tone scan: the CTCSS tone or DCS code a station sends on the frequency
 * in use, read by the rtx thread (core/tone_scan.h). The channel is not
 * touched until a tone found is applied, and the receiver is given back as
 * soon as there is a result.
 */
/* In ui_menu.c */
extern void _ui_drawToneScan(ui_state_t *ui_state);

/** @return why a tone scan cannot run now, NULL if it can. */
static const char *_ui_toneScanWhyNot(void)
{
    if(state.channel.mode != OPMODE_FM)
        return "Tone scan: FM only";
    if(state.channel.am)
        return "No tones in AM";
#ifdef CONFIG_SCAN
    /* Side B is a bare frequency, without tones to set */
    if(state.dwSide != 0)
        return "Dual-Watch: pick A";
#endif
    return NULL;
}

static void _ui_toneScanBegin(void)
{
    ui_state.tone_scan_choose = false;
    ui_state.tone_scan_sel = 0;
    ui_state.tone_scan_hz = state.channel.rx_frequency;
    memset(&ui_state.tone_scan_res, 0, sizeof(ui_state.tone_scan_res));
    ui_state.tone_scan_res.rssi = -127;
    ui_state.tone_scan_digits[0] = '\0';
    ui_state.tone_scan_note = NULL;
    ui_state.tone_scan_why = _ui_toneScanWhyNot();
    if(ui_state.tone_scan_why != NULL)
        return;
    fastCopy_startTone(ui_state.tone_scan_hz, state.settings.sqlLevel);
    ui_state.tone_scan_on = true;
}

/** Open the tone scan from the screen shown */
static void _ui_toneScanOpen(void)
{
#ifdef CONFIG_SCAN
    /* A channel scan ends where it is */
    if(ui_state.scan_on)
        _ui_scanStop();
#endif
    ui_state.tone_scan_from = state.ui_screen;
    if((state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM))
        ui_state.last_main_state = state.ui_screen;
    _ui_toneScanBegin();
    state.ui_screen = TONE_SCAN;
}

static void _ui_toneScanEnd(void)
{
    if(ui_state.tone_scan_on)
        fastCopy_stop();
    ui_state.tone_scan_on = false;
}

/**
 * On each event, before anything else is done with it: the result taken
 * over, and the scan stopped if its screen was left (PTT, a mode asked for)
 * or the channel changed under it.
 */
static void _ui_toneScanTick(void)
{
    if(!ui_state.tone_scan_on)
        return;
    if((state.ui_screen != TONE_SCAN) || macro_menu
       || (_ui_toneScanWhyNot() != NULL)
       || (state.channel.rx_frequency != ui_state.tone_scan_hz))
    {
        _ui_toneScanEnd();
        if(state.ui_screen == TONE_SCAN)
            state.ui_screen = ui_state.tone_scan_from;
        return;
    }
    fastCopy_getTone(&ui_state.tone_scan_res);
    if(ui_state.tone_scan_res.phase >= TONE_SCAN_CTCSS)
        _ui_toneScanEnd();
}

/**
 * The tone scan on another frequency, the VFO's from then on: a tone found is
 * set there.
 */
static void _ui_toneScanTune(freq_t hz, bool *sync_rtx)
{
    if((hz < SCAN_MIN_HZ) || (hz > SCAN_MAX_HZ))
    {
        ui_state.tone_scan_note = "Only 18 to 600 MHz";
        return;
    }
    _ui_toneScanEnd();
    if(ui_state.last_main_state == MAIN_MEM)
    {
        state.ui_screen = MAIN_MEM;
        _ui_toVfo(sync_rtx);
        ui_state.last_main_state = MAIN_VFO;
        if(ui_state.tone_scan_from == MAIN_MEM)
            ui_state.tone_scan_from = MAIN_VFO;
        state.ui_screen = TONE_SCAN;
    }
    _ui_scanTuneVfo(hz, sync_rtx);
    _ui_toneScanBegin();
}

/** Digits and up / down on the tone scan. @return true if the key was used. */
static bool _ui_toneScanFreqKey(kbd_msg_t msg, bool *sync_rtx)
{
    char *digits = ui_state.tone_scan_digits;
    size_t len = strlen(digits);
    bool up = (msg.keys & (KEY_UP | KNOB_LEFT)) != 0;
    bool down = (msg.keys & (KEY_DOWN | KNOB_RIGHT)) != 0;
    bool number = input_isNumberPressed(msg);

    if((len == 0) && !number && !up && !down)
        return false;
    ui_state.tone_scan_note = NULL;
#ifdef CONFIG_CHLIST
    if(state.bank_enabled && (ui_state.last_main_state == MAIN_MEM))
    {
        ui_state.tone_scan_note = "In a zone: this one only";
        return true;
    }
#endif
    if(number)
    {
        if(!msg.repeat && (len < sizeof(ui_state.tone_scan_digits) - 1))
        {
            digits[len] = (char)('0' + input_getPressedNumber(msg));
            digits[len + 1] = '\0';
        }
    }
    else if(len > 0)
    {
        if(msg.keys & KEY_ENTER)
        {
            freq_t hz = scanRange_typed(digits);
            digits[0] = '\0';
            _ui_toneScanTune(hz, sync_rtx);
        }
        else if(msg.keys & KEY_ESC)
            digits[0] = '\0';
        else if(up || down)
            digits[len - 1] = '\0';
    }
    else
        _ui_toneScanTune(freqStep_next(state.channel.rx_frequency,
                                       freq_steps[state.step_index],
                                       up ? 1 : -1),
                         sync_rtx);
    return true;
}

/**
 * Keys of the tone scan: digits type a frequency and up and down step it, on
 * the VFO; green on a tone found asks what to set, then sets
 * it; with nothing found it scans again. Red one step back.
 */
static void _ui_toneScanKey(kbd_msg_t msg, bool *sync_rtx)
{
    const struct toneScanResult *r = &ui_state.tone_scan_res;
    bool found = (r->phase == TONE_SCAN_CTCSS) || (r->phase == TONE_SCAN_DCS);

    if((msg.keys == 0) || msg.long_press)
        return;

    if(ui_state.tone_scan_choose)
    {
        uint8_t sel = ui_state.tone_scan_sel;
        if(msg.keys & (KEY_UP | KNOB_LEFT))
            ui_state.tone_scan_sel = (sel + 2) % 3;
        else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
            ui_state.tone_scan_sel = (sel + 1) % 3;
        else if(msg.keys & KEY_ESC)
            ui_state.tone_scan_choose = false;
        else if(msg.keys & KEY_ENTER)
        {
            uint16_t pos = _ui_tonePickPos(true, r->index,
                                           r->phase == TONE_SCAN_DCS, false);
            if(sel != 2)
                _ui_toneSet(true, pos);
            if(sel != 1)
                _ui_toneSet(false, pos);
            *sync_rtx = true;
            state.ui_screen = ui_state.tone_scan_from;
            _ui_keyNote((sel == 0) ? "TX and RX tone set" :
                        (sel == 1) ? "TX tone set" : "RX tone set");
        }
        return;
    }

#ifdef CONFIG_SCAN
    if(_ui_toneScanFreqKey(msg, sync_rtx))
        return;
#endif

    if(msg.keys & KEY_ESC)
    {
        _ui_toneScanEnd();
        state.ui_screen = ui_state.tone_scan_from;
    }
    else if((msg.keys & KEY_ENTER) && found)
        ui_state.tone_scan_choose = true;
    else if((msg.keys & KEY_ENTER) && !ui_state.tone_scan_on)
        _ui_toneScanBegin();
}
#endif

#ifdef CONFIG_SCAN
/** Dual-Watch is on and can work here (FM, a watch frequency set) */
static bool _ui_dwActive(void)
{
    return state.settings.dwEnabled && (state.settings.dwFreq != 0)
           && (state.channel.mode == OPMODE_FM) && !ui_state.scan_on;
}

/** VFO screen, B or C picked: typing and up/down tune that */
static bool _ui_dwVfoOther(void)
{
#ifdef CONFIG_SIDES
    if ((state.dwSide != 0) && _ui_dwActive())
        return state.settings.sideChannel[state.dwSide - 1] == 0;
#endif
    return (state.dwSide != 0) && _ui_dwActive()
           && (state.ui_screen == MAIN_VFO
               || state.ui_screen == MAIN_VFO_INPUT);
}

/** Dual-Watch turned on with no Watch freq: B starts as A's frequency */
static void _ui_dwDefaultFreq(void)
{
    if (state.settings.dwEnabled && state.settings.dwFreq == 0)
        state.settings.dwFreq = state.channel.rx_frequency;
    if (state.settings.dwEnabled > 1 && state.settings.twFreq == 0)
        state.settings.twFreq = state.channel.rx_frequency;
}

/** Dual-Watch: make A (the channel, 0), B or C the main side */
static void _ui_dwSelect(uint8_t side, bool *sync_rtx)
{
    if (!_ui_dwActive()) {
        _ui_keyNote(state.channel.mode != OPMODE_FM ? "Dual-Watch: FM only"
                                                    : "Dual-Watch is off");
        return;
    }
    if (state.dwSide != side) {
        state.dwSide = side;
        dualWatch_init(&ui_state.dw, getTick());
        *sync_rtx = true;
    }
#ifdef CONFIG_NO_TX
    static const char *const picked[] = { "A picked", "B picked", "C picked" };
#else
    static const char *const picked[] = { "TX on A", "TX on B", "TX on C" };
#endif
    _ui_keyNote(picked[side]);
}

/** Main screens, FM, Dual-Watch on: short * picks A, short # picks B, then
 *  C and B in turn with Triple-Watch */
static bool _ui_dwKey(kbd_msg_t msg, bool *sync_rtx)
{
    if (msg.long_press || !_ui_dwActive() || ui_state.edit_mode)
        return false;
    if (msg.keys == KEY_STAR) {
        _ui_dwSelect(0, sync_rtx);
        return true;
    }
    if (msg.keys == KEY_HASH) {
        _ui_dwSelect((state.dwSide == 1 && _ui_dwSides(&state) > 2) ? 2 : 1,
                     sync_rtx);
        return true;
    }
    return false;
}
#endif

/* The mode the talkgroup hold was set in: released when it changes */
static uint8_t tgHoldMode;

/** Release a DMR, NXDN or P25 talkgroup hold */
static void _ui_tgHoldRelease(void)
{
#ifdef CONFIG_DMR_RX
    dmrStatus_setHold(0);
#endif
#ifdef CONFIG_NXDN_RX
    nxdnStatus_setHold(0);
#endif
#ifdef CONFIG_P25_RX
    p25Status_setHold(0);
#endif
    tgHoldMode = 0;
}

/**
 * TG hold outside T mode: hold the talkgroup of the last group call heard
 * (DMR, NXDN, P25), or release it; FM and the other modes have none.
 */
static void _ui_tgHoldKey(void)
{
    static char note[24];
    uint32_t held = 0, heard = 0;
    bool have = false;

    switch (state.channel.mode) {
#ifdef CONFIG_DMR_RX
        case OPMODE_DMR: {
            static struct dmrStatus st UI_SCRATCH(dmr1);
            held = dmrStatus_hold();
            dmr_getStatus(&st);
            have = st.heardKnown && st.heard.group;
            heard = st.heard.dst;
            break;
        }
#endif
#ifdef CONFIG_NXDN_RX
        case OPMODE_NXDN: {
            static struct nxdnStatus st UI_SCRATCH(nxdn);
            held = nxdnStatus_hold();
            nxdn_getStatus(&st);
            have = st.heardKnown && st.heard.group;
            heard = st.heard.dst;
            break;
        }
#endif
#ifdef CONFIG_P25_RX
        case OPMODE_P25: {
            static struct p25Status st UI_SCRATCH(p25);
            held = p25Status_hold();
            p25_getStatus(&st);
            have = st.heardKnown && st.heard.group && st.heard.dstKnown;
            heard = st.heard.dst;
            break;
        }
#endif
        case OPMODE_FM:
            _ui_keyNote("No TG hold in FM");
            return;
        default:
            _ui_keyNote("No TG hold here");
            return;
    }

    if (held != 0) {
        _ui_tgHoldRelease();
        _ui_keyNote("TG hold off");
        return;
    }
    if (!have || heard == 0) {
        _ui_keyNote("No talkgroup heard yet");
        return;
    }
    switch (state.channel.mode) {
#ifdef CONFIG_DMR_RX
        case OPMODE_DMR:
            dmrStatus_setHold(heard);
            break;
#endif
#ifdef CONFIG_NXDN_RX
        case OPMODE_NXDN:
            nxdnStatus_setHold(heard);
            break;
#endif
#ifdef CONFIG_P25_RX
        case OPMODE_P25:
            p25Status_setHold(heard);
            break;
#endif
        default:
            break;
    }
    tgHoldMode = state.channel.mode;
    snprintf(note, sizeof(note), "Holding TG %lu", (unsigned long)heard);
    _ui_keyNote(note);
}

/* The zones list was opened by a key: Back goes to the main screen */
static bool zonesFromKey;

#ifdef CONFIG_PROG_KEYS
/*
 * The programmable keys, P1 and P2, short and long, as Settings > Custom
 * Keys says (an enum p2Key each). A short press acts when let go; a long
 * one when held long enough. Monitor and Reverse last while the key is
 * held. Torch and TG hold work on any screen, the others on the main
 * screens (Replay on the FM radio too).
 */
struct progKey {
    bool pending;    /* Down, not yet long */
    bool longDone;   /* The long action done, until let go */
    bool held;       /* Monitor or Reverse, until let go */
    uint8_t heldAct;
    uint8_t savedSql;
};

static struct progKey p1State, p2State;
#ifdef CONFIG_TORCH
static bool torchOn;
#endif

#ifdef CONFIG_REPLAY_SAVED
/** From the UI's loop, unlocked: what is being saved, and its end said */
void ui_saveStep(void)
{
#ifdef CONFIG_SAVED_PICTURES
    /* A loop later, for the note to be on the screen: it takes a second */
    if (ui_state.sstv_save == 2) {
        ui_state.sstv_save = 1;
        _ui_keyNote("Saving");
    } else if (ui_state.sstv_save == 1) {
        datetime_t when = { 0 };
        if (state.time.year != 0)
            when = state.time;
        ui_state.sstv_save = 0;
        switch (pictures_save(fmData_sstv(), &when)) {
            case PICTURE_SAVED: _ui_keyNote("Saved"); break;
            case PICTURE_FULL: _ui_keyNote("Full: delete one first"); break;
            default: _ui_keyNote("Not saved"); break;
        }
    }
#endif
    switch (replay_saveStep()) {
        case REPLAY_SAVE_DONE: _ui_keyNote("Saved"); break;
        case REPLAY_SAVE_CUT: _ui_keyNote("Saved what fits"); break;
        case REPLAY_SAVE_FAILED: _ui_keyNote("Not saved"); break;
        default: break;
    }
}
#endif

#ifdef CONFIG_REPLAY_COMPACT
/** Menu > Replay: up and down pick a call, green plays it or stops it */
static void _ui_replayKey(kbd_msg_t msg)
{
    struct replayStatus r;

    replay_get(&r);
    uint8_t total = r.count;
#ifdef CONFIG_REPLAY_SAVED
    total += replay_savedCount();
#endif
#ifdef CONFIG_REPLAY_SAVED
    if (msg.long_press && (msg.keys & KEY_STAR)
        && ui_state.menu_selected >= r.count) {
        if (r.playing)
            _ui_keyNote("Stop it first");
        else if (replay_savedDelete(
                     (uint8_t)(ui_state.menu_selected - r.count)))
            _ui_keyNote("Deleted");
        return;
    }
#endif
    if (msg.long_press || msg.keys == 0)
        return;
    if (msg.keys & KEY_ESC) {
        _ui_menuBack(MENU_TOP);
    } else if (msg.keys & KEY_ENTER) {
        uint8_t index = (uint8_t)(ui_state.menu_selected + 1);
#ifdef CONFIG_REPLAY_SAVED
        if (index > r.count) {
            struct replaySaved s;
            const uint8_t n = index - r.count - 1;
            if (!replay_savedInfo(n, &s))
                return;
            if (!s.playable) {
                _ui_keyNote(!replay_possible() ? "Needs the extra memory"
                            : (s.tag.mode == OPMODE_FM
                               || s.tag.mode == OPMODE_TETRA)
                                ? "Play it in FM or TETRA"
                                : "Play it in a digital mode");
                return;
            }
            /* An erase holds the flash longer than the sound lasts */
            if (replay_saving() != 0) {
                _ui_keyNote("Still saving");
                return;
            }
            index = REPLAY_SAVED(n);
        }
#endif
        if (r.playing && r.index == index)
            replay_stop();
        else
            replay_playIndex(index);
#ifdef CONFIG_REPLAY_SAVED
    } else if (msg.keys & KEY_STAR) {
        const uint8_t on = ui_state.menu_selected;
        if (r.playing) {
            _ui_keyNote("Stop it first");
        } else if (on < r.count) {
            datetime_t when = { 0 };
            if (state.time.year != 0)
                when = state.time;
            switch (replay_save((uint8_t)(on + 1), &when)) {
                case REPLAY_SAVE_STARTED: break; /* The list says so */
                case REPLAY_SAVE_BUSY: _ui_keyNote("Still saving"); break;
                case REPLAY_SAVE_FULL:
                    _ui_keyNote("Full: delete one first");
                    break;
                default: _ui_keyNote("Not saved"); break;
            }
        } else if (on < total) {
            _ui_keyNote("Hold * to delete");
        }
#endif
    } else if (msg.keys & (KEY_UP | KNOB_LEFT)) {
        if (ui_state.menu_selected > 0)
            ui_state.menu_selected--;
    } else if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
        if (ui_state.menu_selected + 1 < total)
            ui_state.menu_selected++;
    }
}
#endif

/** Red stops a replay playing, on any screen, and does nothing else */
static bool _ui_replayRedStop(kbd_msg_t msg)
{
#ifndef CONFIG_REPLAY
    (void)msg;
    return false;
#else
    static bool redStopped;

    if (redStopped) {
        if (msg.keys & KEY_ESC)
            return true;
        redStopped = false;
        if (msg.keys == 0)
            return true;
    }
    if (msg.keys & KEY_ESC) {
        struct replayStatus r;
        replay_get(&r);
        if (r.playing) {
            p2State.pending = false;
            p1State.pending = false;
            replay_stop();
            redStopped = true;
            return true;
        }
    }
    return false;
#endif
}

/** Whether an action works on this screen */
static bool _ui_keyActHere(uint8_t act)
{
    bool mainScreen = (state.ui_screen == MAIN_VFO)
                   || (state.ui_screen == MAIN_MEM);
    switch (act) {
        case P2_NONE:
            return false;
#ifdef CONFIG_SPECTRUM
        case P2_SPECTRUM:
#endif
#ifdef CONFIG_FAST_COPY
        case P2_TONE_SCAN:
#endif
            /* They take the receiver: not while it transmits */
            return mainScreen && !platform_getPttStatus()
                && (rtx_getCurrentStatus().opStatus != TX);
        case P2_TG_HOLD:
#ifndef CONFIG_TORCH
            return mainScreen;
#endif
        case P2_TORCH:
            return true;
        case P2_REPLAY:
#ifdef CONFIG_BCAST_FM
            return mainScreen || (state.ui_screen == BCAST_FM);
#else
            return mainScreen;
#endif
        default:
            return mainScreen;
    }
}

static void _ui_swapRxTx(void)
{
    freq_t f = state.channel.rx_frequency;
    state.channel.rx_frequency = state.channel.tx_frequency;
    state.channel.tx_frequency = f;
}

/** Monitor or Reverse while the key is held */
static void _ui_keyHoldStart(struct progKey *k, uint8_t act, bool *sync_rtx)
{
    if (act == P2_MONITOR) {
        k->savedSql = state.settings.sqlLevel;
#ifdef CONFIG_SIDES
        monitorHeld = true;
#endif
        state.settings.sqlLevel = 0;
    } else if (state.channel.rx_frequency != state.channel.tx_frequency) {
        _ui_swapRxTx();
    } else {
        return;
    }
    k->held = true;
    k->heldAct = act;
    *sync_rtx = true;
}

static void _ui_keyHoldStop(struct progKey *k, bool *sync_rtx)
{
    if (k->heldAct == P2_MONITOR)
        state.settings.sqlLevel = k->savedSql;
    else
        _ui_swapRxTx();
#ifdef CONFIG_SIDES
    if (k->heldAct == P2_MONITOR)
        monitorHeld = false;
#endif
    k->held = false;
    *sync_rtx = true;
}

/** An action done once */


static void _ui_keyDo(uint8_t act, bool *sync_rtx)
{
    if (!_ui_keyActHere(act))
        return;
    switch (act) {
#ifdef CONFIG_REPLAY
        case P2_REPLAY: {
            struct replayStatus r;
            replay_get(&r);
            if (r.count == 0)
                replayNothingUntil = getTick() + 2000;
            replay_play();
            break;
        }
#endif
        case P2_TG_HOLD:
#ifdef CONFIG_TETRA
            if (state.channel.mode == OPMODE_TETRA) {
                if (tetraIds_held() != 0)
                    tetraIds_release();
                else
                    tetraIds_hold(_ui_tetraHoldCandidate());
                break;
            }
#endif
            _ui_tgHoldKey();
            break;
#ifdef CONFIG_TORCH
        case P2_TORCH:
            torchOn = !torchOn;
            if (torchOn)
                platform_ledOn(WHITE);
            else
                platform_ledOff(WHITE);
            break;
#endif
#ifdef CONFIG_SCAN
        case P2_SCAN:
#ifdef CONFIG_TETRA
            /* T mode: the search for the best signal */
            if (state.channel.mode == OPMODE_TETRA) {
                tetraStatus_requestSearch();
                break;
            }
#endif
            if (ui_state.scan_on)
                _ui_scanStopBack(sync_rtx);
            else
                _ui_scanStart(sync_rtx);
            break;
#ifdef CONFIG_SCAN
        case P2_DW_SWAP:
            _ui_dwSelect((uint8_t)((state.dwSide + 1) % _ui_dwSides(&state)),
                         sync_rtx);
            break;
#endif
        case P2_SKIP:
            _ui_scanSkipKey();
            if (ui_state.scan_on)
                _ui_scanHop(getTick(), sync_rtx);
            break;
        case P2_DUAL_WATCH:
            state.settings.dwEnabled =
                (uint8_t)((state.settings.dwEnabled + 1) % (DW_MAX + 1));
            _ui_dwDefaultFreq();
            if (!state.settings.dwEnabled)
                _ui_keyNote("Dual-Watch off");
            else if (state.settings.dwFreq == 0)
                _ui_keyNote("Set Watch freq first");
            else if (state.channel.mode != OPMODE_FM)
                _ui_keyNote("Dual-Watch on (FM)");
            else
                _ui_keyNote(state.settings.dwEnabled > 1 ? "Triple-Watch on"
                                                         : "Dual-Watch on");
            break;
#endif
#ifdef CONFIG_CHLIST
        case P2_ZONES:
            if (chlist_zoneCount() == 0) {
#ifdef CONFIG_MEMZONE
                _ui_keyNote("No zones: Menu > Zones");
#else
                _ui_keyNote("No zones in the list");
#endif
                break;
            }
            /* The list, on the zone in use; Back returns here */
            ui_state.last_main_state = state.ui_screen;
            ui_state.menu_selected = state.bank_enabled
                                   ? (uint8_t)(state.bank + 1) : 0;
            zonesFromKey = true;
            state.ui_screen = MENU_BANK;
            break;
#endif
        case P2_CHAN_VFO:
            if (state.ui_screen == MAIN_VFO)
                _ui_toMemory(sync_rtx);
            else if (state.ui_screen == MAIN_MEM)
                _ui_toVfo(sync_rtx);
            break;
#ifdef CONFIG_TETRA
        case P2_TETRA_FINDER:
            ui_state.last_main_state = state.ui_screen;
            _ui_tetraFinderOpen(false);
            break;
#endif
#ifdef CONFIG_FAST_COPY
        case P2_TONE_SCAN:
        {
            const char *why = _ui_toneScanWhyNot();
            if (why != NULL) {
                _ui_keyNote(why);
                break;
            }
            ui_state.last_main_state = state.ui_screen;
            _ui_toneScanOpen();
            break;
        }
#endif
#ifdef CONFIG_WEATHER
        case P2_WEATHER:
            ui_state.last_main_state = state.ui_screen;
            _ui_weatherOpen();
            break;
#endif
        case P2_KEEP_FREQ:
            state.settings.vfoKeepFreq = !state.settings.vfoKeepFreq;
            _ui_keyNote(state.settings.vfoKeepFreq ? "Mode change: keep freq"
                                                   : "Mode change: own freq");
            break;
        case P2_STEP:
        {
            static char note[20];
            state.step_index = (uint8_t)((state.step_index + 1) % n_freq_steps);
            char k[12];
            freq_stepKhz(k, sizeof(k), freq_steps[state.step_index]);
            snprintf(note, sizeof(note), "Step %s kHz", k);
            _ui_keyNote(note);
            break;
        }
        case P2_POWER:
            state.channel.power = (state.channel.power >= 5000) ? 1000 : 5000;
            *sync_rtx = true;
            vp_announcePower(state.channel.power,
                             vp_getVoiceLevelQueueFlags());
            break;
        case P2_LOCK:
            ui_state.input_locked = !ui_state.input_locked;
            break;
#ifdef CONFIG_SPECTRUM
        case P2_SPECTRUM:
            if (state.channel.mode == OPMODE_FM)
                _ui_spectrumOpen();
            break;
#endif
        default:
            break;
    }
}

/**
 * One programmable key: its short and long actions.
 *
 * @return true if the key was used.
 */
static bool _ui_progKey(kbd_msg_t msg, uint32_t key, uint8_t shortAct,
                        uint8_t longAct, struct progKey *k, bool *sync_rtx)
{
    bool down = (msg.keys & key) != 0;

    if (k->held) {
        if (down)
            return true;
        _ui_keyHoldStop(k, sync_rtx);
        return msg.keys == 0;
    }
    if (k->pending) {
        if (!down) {
            k->pending = false;
            _ui_keyDo(shortAct, sync_rtx);
            return msg.keys == 0;
        }
        if (msg.long_press) {
            k->pending = false;
            k->longDone = true;
#ifdef CONFIG_REPLAY
            if (longAct == P2_NONE && shortAct == P2_REPLAY)
                replay_stop();   /* As before: held, Replay stops */
            else
#endif
            if ((longAct == P2_MONITOR || longAct == P2_REVERSE)
                     && _ui_keyActHere(longAct))
                _ui_keyHoldStart(k, longAct, sync_rtx);
            else
                _ui_keyDo(longAct, sync_rtx);
        }
        return true;
    }
    if (k->longDone) {
        if (down)
            return true;
        k->longDone = false;
        return msg.keys == 0;
    }
    if (!down || msg.long_press || msg.repeat)
        return false;

    bool shortHere = _ui_keyActHere(shortAct);
    if (!shortHere && !_ui_keyActHere(longAct)
        && !(shortAct == P2_REPLAY && longAct == P2_NONE))
        return false;
    if ((shortAct == P2_MONITOR || shortAct == P2_REVERSE) && shortHere) {
        _ui_keyHoldStart(k, shortAct, sync_rtx);
        if (!k->held)
            k->longDone = true;  /* Nothing to reverse: used up */
        return true;
    }
    k->pending = true;
    return true;
}

#ifdef CONFIG_P1_KEY
/** P1, on any screen, before the display wakes */
static bool _ui_p1Key(kbd_msg_t msg, bool *sync_rtx)
{
    return _ui_progKey(msg, KEY_F1, settings_p1Short(&state.settings),
                       settings_keyLong(state.settings.p1Long), &p1State,
                       sync_rtx);
}
#endif

/** P2, and Red stopping a replay */
static bool _ui_p2Key(kbd_msg_t msg, bool *sync_rtx)
{
    if (_ui_replayRedStop(msg))
        return true;
    return _ui_progKey(msg, KEY_F2, state.settings.p2Key % P2_KEYS,
                       settings_keyLong(state.settings.p2Long), &p2State,
                       sync_rtx);
}

static struct progKey redState;

/**
 * Red on the main screens: short and long actions (settings.redShort,
 * redLong; Channel / VFO and Scan by default). In T mode a call heard or a
 * notice shown comes first: red stops or closes it. DMR, NXDN and P25 stop
 * a call before this (_ui_dmrKeys).
 */
static bool _ui_redKey(kbd_msg_t msg, bool *sync_rtx)
{
#ifdef CONFIG_TETRA
    bool fresh = (msg.keys & KEY_ESC) && !msg.long_press && !msg.repeat
              && !redState.pending && !redState.held && !redState.longDone;
    if (fresh && state.channel.mode == OPMODE_TETRA) {
        struct tetraStatus ts;
        tetra_getStatus(&ts);
        bool used = true;
        if (ts.call || tetraSpeech_playing())
            tetraStatus_requestSkip();
        else if (!_ui_tetraClosePopup())
            used = false;
        if (used) {
            redState.longDone = true;   /* Its release, used up */
            return true;
        }
    }
#endif
    return _ui_progKey(msg, KEY_ESC, settings_redShort(&state.settings),
                       settings_redLong(&state.settings), &redState,
                       sync_rtx);
}
#endif

#ifdef CONFIG_BCAST_FM
/* In ui_modes.c */
extern void _ui_drawBcast(ui_state_t *ui_state);

/* A short message on the broadcast FM screen lasts this long */
#define BCAST_NOTE_MS 1500

static void _ui_bcastNote(const char *note)
{
    ui_state.bcast_note = note;
    ui_state.bcast_note_tick = getTick();
}

/* A station as the settings keep it: 100 kHz units, or kHz in AM */
#ifdef CONFIG_BCAST_AM
#define BCAST_AM_NOW (bcast_band() != BCAST_BAND_FM)
#else
#define BCAST_AM_NOW false
#endif
#define BCAST_UNIT (BCAST_AM_NOW ? 1000u : 100000u)

/* LSB or USB, with stations and saved ones of their own, to 10 Hz */
#ifdef CONFIG_BCAST_SSB
#define BCAST_SSB_NOW (bcast_band() >= BCAST_BAND_LSB)
#else
#define BCAST_SSB_NOW false
#endif

/** The station listened to, kept in the settings */
static uint32_t _ui_bcastHz(void);

/** A saved station, Hz: of FM, of all the AM bands, or of both sidebands,
 * with 1 added if it is on the upper one; 0 if there is none */
static uint32_t _ui_bcastSaved(int i)
{
#ifdef CONFIG_BCAST_SSB
    if (BCAST_SSB_NOW)
        return state.settings.bcastSsbPreset[i];
#endif
#ifdef CONFIG_BCAST_AM
    if (BCAST_AM_NOW)
        return state.settings.bcastAmPreset[i] * 1000u;
#endif
    return state.settings.bcastPreset[i] * 100000u;
}

/** The station listened to, as it is saved */
static uint32_t _ui_bcastToSave(void)
{
    uint32_t hz = _ui_bcastHz();
#ifdef CONFIG_BCAST_SSB
    if (bcast_band() == BCAST_BAND_USB)
        hz++;
#endif
    return hz;
}

static void _ui_bcastSave(int i, uint32_t station)
{
#ifdef CONFIG_BCAST_SSB
    if (BCAST_SSB_NOW) {
        state.settings.bcastSsbPreset[i] = station;
        return;
    }
#endif
#ifdef CONFIG_BCAST_AM
    if (BCAST_AM_NOW) {
        state.settings.bcastAmPreset[i] = (uint16_t)(station / BCAST_UNIT);
        return;
    }
#endif
    state.settings.bcastPreset[i] = (uint16_t)(station / BCAST_UNIT);
}

/** The station last listened to in the band in use, Hz */
static uint32_t _ui_bcastKept(void)
{
#ifdef CONFIG_BCAST_SSB
    if (BCAST_SSB_NOW)
        return state.settings.bcastSsbHz[bcast_band() - BCAST_BAND_LSB];
#endif
#ifdef CONFIG_BCAST_AM
    if (BCAST_AM_NOW)
        return state.settings.bcastKhz[bcast_band() - 1] * 1000u;
#endif
    return (uint32_t)state.settings.bcastFreq * 100000u;
}

static void _ui_bcastKeep(uint32_t hz)
{
#ifdef CONFIG_BCAST_SSB
    if (BCAST_SSB_NOW) {
        state.settings.bcastSsbHz[bcast_band() - BCAST_BAND_LSB] = hz;
        return;
    }
#endif
#ifdef CONFIG_BCAST_AM
    if (BCAST_AM_NOW) {
        state.settings.bcastKhz[bcast_band() - 1] = (uint16_t)(hz / 1000u);
        return;
    }
#endif
    state.settings.bcastFreq = (uint16_t)(hz / 100000u);
}

static uint32_t _ui_bcastHz(void)
{
    struct bcastStatus st;
    bcast_get(&st);
    if (st.state != BCAST_OFF)
        return st.hz;
    return bcast_clamp(_ui_bcastKept());
}

static void _ui_bcastTune(uint32_t hz)
{
    hz = bcast_clamp(hz);
    _ui_bcastKeep(hz);
    bcast_tune(hz);
}

/** A step up (+1) or down (-1); in a sideband, of so many Hz */
static void _ui_bcastMove(int dir, uint32_t hz)
{
    const uint32_t from = _ui_bcastHz();
    if (!BCAST_SSB_NOW)
        _ui_bcastTune(bcast_step(from, dir));
    else
        _ui_bcastTune((dir > 0) ? from + hz : from - hz);
}

#ifdef CONFIG_BCAST_AM
/** Go to another band, on the station listened to there */
static void _ui_bcastBand(uint8_t band)
{
    _ui_bcastKeep(_ui_bcastHz());
    bcast_setBand(band);
    state.settings.bcastBand = bcast_band();
    _ui_bcastTune(_ui_bcastKept());
}

/** The band an AM station saved is in: the one in use if it can be */
static void _ui_bcastBandFor(uint32_t hz)
{
    const struct bcastBand *b = &bcastBands[bcast_band()];
    if (hz >= b->lo && hz <= b->hi)
        return;
    for (uint8_t i = 1; i <= BCAST_BAND_SW; i++) {
        if (hz >= bcastBands[i].lo && hz <= bcastBands[i].hi) {
            _ui_bcastBand(i);
            return;
        }
    }
}
#endif

/**
 * Menu > FM radio: listen to broadcast FM, on the station last listened to.
 */
static void _ui_bcastOpen(bool *sync_rtx)
{
    // PTT still transmits on the channel, as on the main screens
    state.txDisable = false;
    *sync_rtx = true;
    ui_state.bcast_digits[0] = '\0';
    ui_state.bcast_pending = 0;
    ui_state.bcast_note = NULL;
#ifdef CONFIG_BCAST_AM
    bcast_setBand(state.settings.bcastBand);
#endif
    if (state.channel.mode == OPMODE_FM)
        bcast_start(bcast_clamp(_ui_bcastKept()));
    state.ui_screen = BCAST_FM;
}

static void _ui_bcastClose(void)
{
    if (bcast_requested())
        _ui_bcastKeep(_ui_bcastHz());
    bcast_stop();
    state.ui_screen = ui_state.last_main_state;
}

/**
 * A frequency typed: 3 digits (98.1), or 4 from 100 MHz up (101.5). Green
 * takes fewer as whole MHz (88 for 88.0).
 *
 * @param whole: green was pressed.
 * @return true if the digits were used.
 */
static bool _ui_bcastTyped(bool whole)
{
    const char *d = ui_state.bcast_digits;
    size_t n = strlen(d);
    size_t full = (d[0] == '1') ? 4 : 3;
    uint32_t v = (uint32_t)atoi(d);

    if (n == 0)
        return false;
#ifdef CONFIG_BCAST_AM
    if (BCAST_AM_NOW) {
        /* kHz: as many digits as the top of the band has, or one fewer when
         * they could not be more */
        const struct bcastBand *b = &bcastBands[bcast_band()];
        if (!whole && v * 10000u <= b->hi && n + 1 < sizeof(ui_state.bcast_digits))
            return false;
        ui_state.bcast_digits[0] = '\0';
        if (v * 1000u < b->lo || v * 1000u > b->hi)
            _ui_bcastNote("Not in this band");
        else
            _ui_bcastTune(v * 1000u);
        return true;
    }
#endif
    if (n < full && !whole)
        return false;

    uint32_t hz = (n == full) ? v * 100000u : v * 1000000u;
    ui_state.bcast_digits[0] = '\0';
    if (hz < BCAST_MIN_HZ || hz > BCAST_MAX_HZ) {
        _ui_bcastNote("not in 87.5-108");
        return true;
    }
    _ui_bcastTune(hz);
    return true;
}

/** The next saved station up (+1) or down (-1) from the one playing */
static void _ui_bcastPreset(int dir)
{
    const uint32_t now = _ui_bcastToSave();
    int idx = -1;

    for (int i = 0; i < BCAST_PRESETS; i++) {
        if (_ui_bcastSaved(i) == now)
            idx = i;
    }
    for (int k = 1; k <= BCAST_PRESETS; k++) {
        int i = ((idx < 0 ? (dir > 0 ? -1 : 0) : idx) + dir * k
                 + 2 * BCAST_PRESETS) % BCAST_PRESETS;
        if (_ui_bcastSaved(i) != 0) {
            uint32_t hz = _ui_bcastSaved(i);
#ifdef CONFIG_BCAST_SSB
            if (BCAST_SSB_NOW) {
                const uint8_t side = BCAST_BAND_LSB + (hz & 1);
                hz &= ~1u;
                if (side != bcast_band())
                    _ui_bcastBand(side);
            } else
#endif
#ifdef CONFIG_BCAST_AM
            if (BCAST_AM_NOW)
                _ui_bcastBandFor(hz);
#endif
            _ui_bcastTune(hz);
            return;
        }
    }
    _ui_bcastNote("no stations saved");
}

/**
 * Keys of the broadcast FM screen: up / down tune 100 kHz, held they seek;
 * numbers type a frequency, held they save the station there; in a sideband
 * the arrows move 1 kHz, held 10 kHz, left and right 10 Hz; * and #
 * go through the saved stations; red goes back. A number or arrow acts when
 * let go, so that holding it does only its long press.
 */
static void _ui_bcastKey(kbd_msg_t msg)
{
    static const char *saved[BCAST_PRESETS] = {
        "saved on 1", "saved on 2", "saved on 3", "saved on 4", "saved on 5",
        "saved on 6", "saved on 7", "saved on 8", "saved on 9",
    };
    uint32_t pending = ui_state.bcast_pending;
    bool fm = state.channel.mode == OPMODE_FM;

    if (msg.keys & KEY_ESC) {
        if (ui_state.bcast_digits[0] != '\0')
            ui_state.bcast_digits[0] = '\0';
        else
            _ui_bcastClose();
        ui_state.bcast_pending = 0;
        return;
    }
    if (!fm)
        return;

    // Let go before its long press: the short action
    if (pending != 0 && (msg.keys & pending) == 0) {
        ui_state.bcast_pending = 0;
        if (pending & (KEY_UP | KEY_DOWN)) {
            _ui_bcastMove((pending & KEY_UP) ? 1 : -1, 1000);
        } else {
            size_t n = strlen(ui_state.bcast_digits);
            if (n + 1 < sizeof(ui_state.bcast_digits)) {
                ui_state.bcast_digits[n] = '0' + __builtin_ctz(pending);
                ui_state.bcast_digits[n + 1] = '\0';
            }
            _ui_bcastTyped(false);
        }
        if (msg.keys == 0)
            return;
    }

    if (msg.long_press) {
        if (pending & (KEY_UP | KEY_DOWN)) {
            ui_state.bcast_pending = 0;
            ui_state.bcast_digits[0] = '\0';
            if (BCAST_SSB_NOW)
                _ui_bcastMove((pending & KEY_UP) ? 1 : -1, 10000);
            else
                bcast_seek((pending & KEY_UP) ? 1 : -1);
        } else if (pending & KBD_NUM_MASK) {
            uint8_t n = (uint8_t)__builtin_ctz(pending);
            ui_state.bcast_pending = 0;
            if (n >= 1 && n <= BCAST_PRESETS) {
                _ui_bcastSave(n - 1, _ui_bcastToSave());
                _ui_bcastNote(saved[n - 1]);
            }
        }
        return;
    }

    if (msg.keys == KEY_UP || msg.keys == KEY_DOWN) {
        ui_state.bcast_pending = msg.keys;
    } else if (msg.keys & KNOB_RIGHT) {
        _ui_bcastTune(bcast_step(_ui_bcastHz(), 1));
    } else if (msg.keys & KNOB_LEFT) {
        _ui_bcastTune(bcast_step(_ui_bcastHz(), -1));
    } else if (input_isNumberPressed(msg)) {
        keyboard_t number = msg.keys & KBD_NUM_MASK;
        if ((number & (number - 1)) == 0)
            ui_state.bcast_pending = number;
    } else if (msg.keys & KEY_STAR) {
        _ui_bcastPreset(-1);
    } else if (msg.keys & KEY_HASH) {
        _ui_bcastPreset(1);
    } else if (msg.keys & KEY_ENTER) {
#ifdef CONFIG_BCAST_AM
        if (ui_state.bcast_digits[0] == '\0') {
            _ui_bcastBand((bcast_band() + 1) % bcast_bands());
            return;
        }
#endif
        _ui_bcastTyped(true);
#ifdef CONFIG_BCAST_AM
    } else if (msg.keys & (KEY_LEFT | KEY_RIGHT)) {
        if (BCAST_SSB_NOW)
            _ui_bcastMove((msg.keys & KEY_RIGHT) ? 1 : -1, 10);
        else
            bcast_seek((msg.keys & KEY_RIGHT) ? 1 : -1);
#endif
    }
}
#endif

static void _ui_textInputReset(char *buf, size_t bufSize);
static void _ui_textInputKeypad(char *buf, uint8_t max_len, kbd_msg_t msg,
                                bool callsign);
static void _ui_textInputConfirm(char *buf);
static void _ui_textInputDel(char *buf);
static void _ui_menuBack(uint8_t prev_state);

/*
 * Menu > Channel edit (the saved channel slots of core/memch.h): left out of
 * the menu since 2026-12-20, the front panel programming of the channel list
 * does what it did. Define CONFIG_MEMCH_MENU to build it again. The slots
 * themselves stay: they are channels after the list's (channel selection,
 * scan) and the PC link reads them.
 */
#ifdef CONFIG_MEMCH_MENU
/* In ui_menu.c */
extern void _ui_drawSettingsMemory(ui_state_t *ui_state);
#ifdef CONFIG_MEMZONE
extern void _ui_drawZones(ui_state_t *ui_state);
#endif

/* Menu > Channel edit: status shown in the title for a while */
static char memStatusText[24];

/* The modes a slot can hold, in the order Mode steps through them */
static const uint8_t memModes[] = {
    OPMODE_FM,
#ifdef CONFIG_DMR_RX
    OPMODE_DMR,
#endif
#ifdef CONFIG_NXDN_RX
    OPMODE_NXDN,
#endif
#ifdef CONFIG_P25_RX
    OPMODE_P25,
#endif
#ifdef CONFIG_TETRA
    OPMODE_TETRA,
#endif
#ifdef CONFIG_M17
    OPMODE_M17,
#endif
#ifdef CONFIG_DSTAR
    OPMODE_DSTAR,
#endif
#ifdef CONFIG_YSF
    OPMODE_YSF,
#endif
#ifdef CONFIG_DPMR
    OPMODE_DPMR,
#endif
};

/** Open Menu > Channel edit, on the slot used last */
static void _ui_memoryOpen(void)
{
    state.ui_screen = SETTINGS_MEMORY;
    ui_state.mem_actions = false;
    ui_state.mem_naming = false;
    ui_state.mem_form = false;
    ui_state.mem_typing = 0;
    ui_state.mem_delete_armed = false;
    ui_state.mem_status = NULL;
}

/** The actions offered for a slot: New and Save alone if empty */
static uint8_t _ui_memoryActionCount(uint8_t slot)
{
    return memch_used(slot) ? 4 : 2;
}

/** The n-th action offered for a slot */
static uint8_t _ui_memoryActionAt(uint8_t slot, uint8_t n)
{
    if (!memch_used(slot))
        return (n == 0) ? MEM_EDIT : MEM_SAVE;
    return n;
}

/*
 * The channels in use are kept by their place in the list, or in a zone,
 * which moves when a slot is filled or cleared or a zone changes: they are
 * found again by their slot.
 */
struct memPlaces {
    int slot[3]; /* Of A, B and C, -1 if on none */
};

static int32_t _ui_memBase(void)
{
#ifdef CONFIG_CHLIST
    return (int32_t)chlist_channelCount();
#else
    return 0;
#endif
}

static int _ui_memSlotOf(int32_t at)
{
    at -= _ui_memBase();
    return at >= 0 ? memch_nth((uint16_t)at) : -1;
}

/** Its place in the whole list, -1 if it is empty now */
static int32_t _ui_memPlaceOf(int slot)
{
    if (slot < 0 || !memch_used((uint16_t)slot))
        return -1;
    int32_t at = _ui_memBase();
    for (int s = 0; s < slot; s++)
        at += memch_used((uint16_t)s) ? 1 : 0;
    return at;
}

static struct memPlaces _ui_memPlaces(void)
{
    struct memPlaces p = { { -1, -1, -1 } };
    const int32_t at = state.bank_enabled
                         ? cps_readBankData(state.bank,
                                            (uint16_t)state.channel_index)
                         : state.channel_index;
    p.slot[0] = _ui_memSlotOf(at);
#ifdef CONFIG_SIDES
    for (int i = 0; i < 2; i++)
        if (state.settings.sideChannel[i] != 0)
            p.slot[i + 1] = _ui_memSlotOf(state.settings.sideChannel[i] - 1);
#endif
    return p;
}

static void _ui_memPlacesBack(const struct memPlaces *p)
{
    int32_t at = _ui_memPlaceOf(p->slot[0]);
    if (p->slot[0] >= 0) {
        if (at < 0) {
            state.bank_enabled = false;
            at = 0;
        }
        if (state.bank_enabled) {
            const int32_t n = _ui_scanChannelCount();
            int32_t i = 0;
            while (i < n && cps_readBankData(state.bank, (uint16_t)i) != at)
                i++;
            if (i < n)
                at = i;
            else
                state.bank_enabled = false;
        }
        state.channel_index = (uint16_t)at;
        if (ui_state.last_main_state == MAIN_MEM)
            state.channel_number = _ui_numberInMode(at, state.channel.mode);
    }
#ifdef CONFIG_SIDES
    for (int i = 0; i < 2; i++)
        if (p->slot[i + 1] >= 0)
            state.settings.sideChannel[i] =
                (uint16_t)(_ui_memPlaceOf(p->slot[i + 1]) + 1);
#endif
}

/** Fill a slot, or clear it if ch is NULL. @return 0, -1 if it failed */
static int _ui_memStore(uint8_t slot, const channel_t *ch,
                        const struct memchCodes *codes)
{
    const struct memPlaces kept = _ui_memPlaces();
#ifdef CONFIG_PLACES
    channel_t was;
    const uint32_t wasHz = memch_read(slot, &was) ? was.rx_frequency : 0;
    struct place at;
    const bool placed = places_get(slot, wasHz, &at);
#endif
    int result = ch != NULL ? memch_write(slot, ch, codes)
                            : memch_delete(slot);
#ifdef CONFIG_PLACES
    // Cleared, or another channel: its place is not this one's
    if (result == 0 && placed && (ch == NULL || ch->rx_frequency != wasHz))
        places_set(slot, 0, NULL);
#endif
#ifdef CONFIG_MEMZONE
    if (result == 0 && ch == NULL)
        result = memzone_setOfSlot(slot, 0);
    else if (result == 0 && ch == &ui_state.mem_ch) /* From the form */
        result = memzone_setOfSlot(slot, ui_state.zones.ofSlot);
#endif
    _ui_memPlacesBack(&kept);
    return result;
}

/* A slot's number, as the list shows it */
#ifdef CONFIG_UI_TALL
#define MEM_SLOT_MARK "#"
#else
#define MEM_SLOT_MARK "M"
#endif

/** Say what an action did, in the title: "Saved to M5" */
static void _ui_memoryStatus(const char *what, uint8_t slot)
{
    sniprintf(memStatusText, sizeof(memStatusText), "%s " MEM_SLOT_MARK "%u", what,
              slot + 1);
    ui_state.mem_status = memStatusText;
}

/** Back from a slot's actions or form to the list */
static void _ui_memoryToList(void)
{
    ui_state.edit_mode = false;
    ui_state.mem_actions = false;
    ui_state.mem_naming = false;
    ui_state.mem_form = false;
    ui_state.mem_typing = 0;
    ui_state.mem_delete_armed = false;
}

/**
 * The radio's codes for a mode (struct memchCodes): what a channel saved
 * from the one in use keeps.
 */
static void _ui_memCodesNow(uint8_t mode, struct memchCodes *c)
{
    memset(c, 0, sizeof(*c));
    switch (mode) {
#ifdef CONFIG_DMR_RX
        case OPMODE_DMR:
            c->rx = state.settings.dmrColourCode;
            c->tx = state.settings.dmrTxCc;
            c->txTg = state.settings.dmrTxTg;
            break;
#endif
#ifdef CONFIG_NXDN_RX
        case OPMODE_NXDN:
            c->rx = (uint8_t)(state.settings.nxdnRan
                              | (state.nxdn96 ? MEMCH_NXDN96 : 0));
            c->tx = state.settings.nxdnTxRan;
            c->txTg = state.settings.nxdnTxTg;
            break;
#endif
#ifdef CONFIG_P25_RX
        case OPMODE_P25:
            c->txTg = state.settings.p25TxTg;
            break;
#endif
#ifdef CONFIG_M17
        case OPMODE_M17:
            c->rx = (uint8_t)(state.settings.m17_can + 1);
            break;
#endif
#ifdef CONFIG_DPMR
        case OPMODE_DPMR:
            c->rx = state.settings.dpmrCode;
            c->tx = state.settings.dpmrTxCode;
            c->txTg = state.settings.dpmrTxTo;
            break;
#endif
        default:
            break;
    }
}

#ifdef CONFIG_FAST_COPY_ALL
/**
 * * on the fast copy screen: what was found goes to the VFO as with green,
 * and to the first empty slot. What was not read is not taken from the VFO:
 * any code is received then.
 */
static void _ui_fastCopySave(bool *sync_rtx)
{
    struct fastCopyIds ids;
    memset(&ids, 0, sizeof(ids));
    if (fastCopyReading)
        _ui_fastCopyReadIds(fastCopyHz, fastCopyFrom.mode, &ids);

    _ui_fastCopyApply(sync_rtx);

    uint8_t slot = 0;
    while (slot < MEMCH_SLOTS && memch_used(slot))
        slot++;
    if (slot == MEMCH_SLOTS) {
        _ui_keyNote("No empty channel left");
        return;
    }

    channel_t ch = state.channel;
    struct memchCodes codes;
    ch.name[0] = '\0'; /* The slot is named by its frequency */
    _ui_memCodesNow(ch.mode, &codes);
    if (!ids.codeKnown) {
        codes.rx &= MEMCH_NXDN96;
        codes.tx = 0;
    }
    if (!ids.dstKnown || !ids.group)
        codes.txTg = 0;
    else if (ch.mode != OPMODE_DPMR)
        sniprintf(ch.name, sizeof(ch.name), "TG %lu", (unsigned long)ids.dst);

    if (_ui_memStore(slot, &ch, &codes) != 0) {
        _ui_keyNote("Can't save it");
        return;
    }
    _ui_memoryStatus("Saved to", slot);
    ui_state.mem_status = NULL; /* Said on the main screen */
    _ui_keyNote(memStatusText);
}
#endif

#endif /* CONFIG_MEMCH_MENU */

/* Loading a saved channel (channel selection) uses this one */
#ifdef CONFIG_MEMCH
static void _ui_memApplyCodes(uint16_t slot, uint8_t mode)
{
    struct memchCodes c;
    if (!memch_codes(slot, &c))
        return;
    switch (mode) {
#ifdef CONFIG_DMR_RX
        case OPMODE_DMR:
            state.settings.dmrColourCode = (c.rx <= 16) ? c.rx : 0;
            state.settings.dmrTxCc = (c.tx <= 16) ? c.tx : 0;
            state.settings.dmrTxTg = c.txTg;
            _ui_dmrApplySettings();
            break;
#endif
#ifdef CONFIG_NXDN_RX
        case OPMODE_NXDN:
            state.nxdn96 = (c.rx & MEMCH_NXDN96) != 0;
            c.rx &= (uint8_t)~MEMCH_NXDN96;
            state.settings.nxdnRan = (c.rx <= 64) ? c.rx : 0;
            state.settings.nxdnTxRan = (c.tx <= 64) ? c.tx : 0;
            state.settings.nxdnTxTg = (uint16_t)c.txTg;
            _ui_nxdnApplySettings();
            break;
#endif
#ifdef CONFIG_P25_RX
        case OPMODE_P25:
            state.settings.p25TxTg = (uint16_t)c.txTg;
            break;
#endif
#ifdef CONFIG_M17
        case OPMODE_M17:
            if (c.rx != 0)
                state.settings.m17_can = (uint8_t)((c.rx - 1) & 0x0f);
            break;
#endif
#ifdef CONFIG_DPMR
        case OPMODE_DPMR:
            state.settings.dpmrCode = (c.rx <= 64) ? c.rx : 0;
            state.settings.dpmrTxCode = (c.tx <= 64) ? c.tx : 0;
            state.settings.dpmrTxTo = c.txTg;
            _ui_dpmrApplySettings();
            break;
#endif
        default:
            break;
    }
}
#endif /* CONFIG_MEMCH */

#ifdef CONFIG_MEMCH_MENU
/** Go to a saved channel: memory mode on it (after the list's channels) */
static void _ui_memoryGo(uint8_t slot, bool *sync_rtx)
{
    uint16_t n = 0;
    for (uint8_t s = 0; s < slot; s++)
        if (memch_used(s))
            n++;
    int base = 0;
#ifdef CONFIG_CHLIST
    base = (int)chlist_channelCount();
#endif
    _ui_memoryToList();
    if (_ui_fsm_loadChannel((int16_t)(base + n), sync_rtx) != -1) {
        ui_state.last_main_state = MAIN_MEM;
        state.ui_screen = MAIN_MEM;
    }
}

/** A mode with a transmit side, so a TX frequency, power and RX only */
static bool _ui_memTransmits(uint8_t mode)
{
    return (mode == OPMODE_FM) || (mode == OPMODE_DMR)
        || (mode == OPMODE_NXDN) || (mode == OPMODE_M17)
#ifdef CONFIG_P25_TX
        || (mode == OPMODE_P25)
#endif
#ifdef CONFIG_DPMR_TX
        || (mode == OPMODE_DPMR)
#endif
        ;
}

/** Open the form of a slot: its channel, or a new one from the one in use */
static void _ui_memFormOpen(uint8_t slot)
{
    channel_t *ch = &ui_state.mem_ch;
    if (memch_read(slot, ch)) {
        memch_codes(slot, &ui_state.mem_codes);
#ifdef CONFIG_MEMZONE
        ui_state.zones.ofSlot = memzone_ofSlot(slot);
#endif
    } else {
#ifdef CONFIG_MEMZONE
        /* A new one goes in the zone in use */
        ui_state.zones.ofSlot =
            state.bank_enabled && state.bank < memzone_count()
                ? 1ul << state.bank : 0;
#endif
        *ch = state.channel;
        ch->name[0] = '\0';
        bool known = false;
        for (size_t i = 0; i < sizeof(memModes); i++)
            known |= (memModes[i] == ch->mode);
        if (!known)
            ch->mode = OPMODE_FM;
        _ui_memCodesNow(ch->mode, &ui_state.mem_codes);
    }
    if (!_ui_memTransmits(ch->mode)) {
        ch->tx_frequency = ch->rx_frequency;
        ch->rx_only = 1;
    }
    ui_state.mem_form = true;
    ui_state.mem_actions = false;
    ui_state.edit_mode = false;
    ui_state.mem_row = 0;
    ui_state.mem_typing = 0;
}

/** Change a row of the form one step: Mode, Width, Power, tones, codes... */
static void _ui_memFormStep(uint8_t row, int step)
{
    static const uint32_t powers[] = { 1000, 2500, 5000 };
    channel_t *ch = &ui_state.mem_ch;
    struct memchCodes *c = &ui_state.mem_codes;
    size_t i;

    switch (row) {
        case MF_MODE: {
            size_t n = sizeof(memModes);
            for (i = 0; i < n && memModes[i] != ch->mode; i++)
                ;
            i = (i < n) ? i : 0;
            ch->mode = memModes[(i + n + step) % n];
            memset(&ch->fm, 0, sizeof(ch->fm));
            ch->rxDcs = ch->txDcs = ch->rxDcsInv = ch->txDcsInv = 0;
            _ui_memCodesNow(ch->mode, c);
            if (_ui_memTransmits(ch->mode)) {
                ch->rx_only = 0;
            } else {
                ch->tx_frequency = ch->rx_frequency;
                ch->rx_only = 1;
            }
            break;
        }
        case MF_WIDTH:
            _ui_fmWidthNext(ch);
            break;
        case MF_POWER:
            for (i = 0; i < 2 && ch->power > powers[i]; i++)
                ;
            i = (i + 3 + step) % 3;
            ch->power = powers[i];
            break;
        case MF_RX_TONE:
        case MF_TX_TONE: {
            // Off, then the tones and codes, around (the tone picker's)
            bool tx = (row == MF_TX_TONE);
            uint16_t count = _ui_tonePickCount();
            uint16_t pos = tx ? _ui_tonePickPos(ch->fm.txToneEn, ch->fm.txTone,
                                                ch->txDcs, ch->txDcsInv)
                              : _ui_tonePickPos(ch->fm.rxToneEn, ch->fm.rxTone,
                                                ch->rxDcs, ch->rxDcsInv);
            pos = (uint16_t)((pos + count + step) % count);
            bool on, dcs, inv;
            uint8_t idx;
            _ui_tonePickGet(pos, &on, &idx, &dcs, &inv);
            if (tx) {
                ch->fm.txToneEn = on;
                ch->fm.txTone = idx;
                ch->txDcs = dcs;
                ch->txDcsInv = inv;
            } else {
                ch->fm.rxToneEn = on;
                ch->fm.rxTone = idx;
                ch->rxDcs = dcs;
                ch->rxDcsInv = inv;
            }
            break;
        }
        case MF_RX_CODE:
        case MF_TX_CODE: {
            // 0 (any or default), then the codes + 1
            int count = (ch->mode == OPMODE_NXDN || ch->mode == OPMODE_DPMR)
                      ? 65 : 17;
            uint8_t *v = (row == MF_RX_CODE) ? &c->rx : &c->tx;
            // NXDN96's mark is in the RAN received
            uint8_t rate = (ch->mode == OPMODE_NXDN) && (row == MF_RX_CODE)
                         ? (*v & MEMCH_NXDN96) : 0;
            *v = (uint8_t)((((*v ^ rate) + count + step) % count) | rate);
            break;
        }
        case MF_RATE:
            c->rx ^= MEMCH_NXDN96;
            break;
        case MF_RX_ONLY:
            ch->rx_only = !ch->rx_only;
            break;
        default:
            break;
    }
}

/** The digits typed in a frequency row, as Hz: three before the point */
static freq_t _ui_memTypedHz(void)
{
    char d[10] = "000000000";
    size_t n = strlen(ui_state.mem_digits);
    memcpy(d, ui_state.mem_digits, (n > 9) ? 9 : n);
    return (freq_t)strtoul(d, NULL, 10);
}

/** Take the number typed in a row */
static void _ui_memTypedApply(void)
{
    channel_t *ch = &ui_state.mem_ch;
    if (ui_state.mem_typing == MF_TX_TG) {
#ifdef CONFIG_DPMR_TX
        if (ch->mode == OPMODE_DPMR) {
            uint32_t to = dpmrTx_parseId(ui_state.mem_digits, true);
            if (to != 0 || ui_state.mem_digits[0] == '\0')
                ui_state.mem_codes.txTg = to;
            else
                ui_state.mem_status = "Not a dPMR ID";
            return;
        }
#endif
        uint32_t tg = (uint32_t)strtoul(ui_state.mem_digits, NULL, 10);
        if (ch->mode == OPMODE_NXDN && tg > 65535)
            tg = 65535;
        if (tg > 16777215)
            tg = 16777215;
        ui_state.mem_codes.txTg = tg;
        return;
    }
    if (ui_state.mem_digits[0] == '\0')
        return;
    freq_t hz = _ui_memTypedHz();
    if (!_ui_freq_check_limits(hz)) {
        ui_state.mem_status = "Out of band";
        return;
    }
    if (ui_state.mem_typing == MF_RX) {
        // The TX frequency follows when it was the same (simplex)
        if (ch->tx_frequency == ch->rx_frequency
            || !_ui_memTransmits(ch->mode))
            ch->tx_frequency = hz;
        ch->rx_frequency = hz;
    } else {
        ch->tx_frequency = hz;
    }
}

#ifdef CONFIG_PLACES
/** Programming > Set position here: of the slot's channel as it is saved */
static void _ui_setPlace(uint8_t slot)
{
    channel_t ch;
    const gps_t *g = &state.gps_data;
    const struct place at = { g->latitude, g->longitude };
    if (!memch_read(slot, &ch))
        ui_state.mem_status = "Save the channel first";
    else if (!state.settings.gps_enabled || g->fix_quality == 0
             || g->fix_quality == 6)
        ui_state.mem_status = state.settings.gps_enabled ? "No GPS fix yet"
                                                         : "GPS is off";
    else if (places_set(slot, ch.rx_frequency, &at) != 0)
        ui_state.mem_status = "Write failed";
    else
        ui_state.mem_status = "Position saved";
}

static void _ui_forgetPlace(uint8_t slot)
{
    if (places_set(slot, 0, NULL) == 0)
        ui_state.mem_status = "Position removed";
    else
        ui_state.mem_status = "Write failed";
}
#endif

/**
 * A slot's form: up and down choose a row; green on it types a name, a
 * frequency or a talkgroup (digits also start typing in those rows), on
 * Save writes the slot, on the others changes it with up and down until
 * green or red (edit mode, as the settings). Red leaves without saving.
 */
static void _ui_memFormKeys(kbd_msg_t msg)
{
    uint8_t rows[MF_NUM];
    uint8_t n = _ui_memFormRows(&ui_state.mem_ch, rows);
    if (ui_state.mem_row >= n)
        ui_state.mem_row = (uint8_t)(n - 1);
    uint8_t row = rows[ui_state.mem_row];
    uint8_t slot = ui_state.mem_slot;

    // A number being typed
    if (ui_state.mem_typing != 0) {
        size_t len = strlen(ui_state.mem_digits);
        bool dpmrId = (ui_state.mem_typing == MF_TX_TG)
                   && (ui_state.mem_ch.mode == OPMODE_DPMR);
        size_t max = dpmrId ? 7 : (ui_state.mem_typing == MF_TX_TG) ? 8 : 9;
        if (msg.keys & KEY_ENTER) {
            _ui_memTypedApply();
            ui_state.mem_typing = 0;
        } else if (msg.keys & KEY_ESC) {
            ui_state.mem_typing = 0;
        } else if (msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
            if (len > 0)
                ui_state.mem_digits[len - 1] = '\0';
        } else if (input_isNumberPressed(msg) && (len < max)) {
            ui_state.mem_digits[len] = (char)('0' + input_getPressedNumber(msg));
            ui_state.mem_digits[len + 1] = '\0';
        } else if (dpmrId && (msg.keys & KEY_STAR) && (len < max)) {
            // A talkgroup's wild card, or an All Call's
            ui_state.mem_digits[len] = '*';
            ui_state.mem_digits[len + 1] = '\0';
        }
        return;
    }

    if (msg.long_press)
        return;

    // Changing a row's value
    if (ui_state.edit_mode) {
        if (msg.keys & (KEY_UP | KEY_RIGHT | KNOB_RIGHT))
            _ui_memFormStep(row, 1);
        else if (msg.keys & (KEY_DOWN | KEY_LEFT | KNOB_LEFT))
            _ui_memFormStep(row, -1);
        else if (msg.keys & (KEY_ENTER | KEY_ESC))
            ui_state.edit_mode = false;
        return;
    }

    bool numberRow = (row == MF_RX) || (row == MF_TX) || (row == MF_TX_TG);
    if (msg.keys != 0) /* Letting go of a key leaves what it said */
        ui_state.mem_status = NULL;
    if (msg.keys & (KEY_UP | KNOB_LEFT)) {
        if (ui_state.mem_row > 0)
            ui_state.mem_row--;
    } else if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
        if (ui_state.mem_row + 1 < n)
            ui_state.mem_row++;
    } else if (msg.keys & KEY_ESC) {
        // Back to the slot's actions (a new one: the list), unsaved
        bool used = memch_used(slot);
        _ui_memoryToList();
        ui_state.mem_actions = used;
#ifdef CONFIG_PLACES
    } else if ((row == MF_PLACE) && (msg.keys & KEY_HASH)) {
        _ui_forgetPlace(slot);
#endif
    } else if (numberRow && input_isNumberPressed(msg)) {
        ui_state.mem_typing = row;
        ui_state.mem_digits[0] = (char)('0' + input_getPressedNumber(msg));
        ui_state.mem_digits[1] = '\0';
    } else if ((row == MF_TX_TG) && (msg.keys & KEY_STAR)
               && (ui_state.mem_ch.mode == OPMODE_DPMR)) {
        ui_state.mem_typing = row;
        strcpy(ui_state.mem_digits, "*");
    } else if (msg.keys & KEY_ENTER) {
        switch (row) {
            case MF_NAME:
                _ui_textInputReset(ui_state.new_name,
                                   sizeof(ui_state.new_name));
                ui_state.mem_naming = true;
                break;
            case MF_RX:
            case MF_TX:
            case MF_TX_TG:
                ui_state.mem_typing = row;
                ui_state.mem_digits[0] = '\0';
                break;
#ifdef CONFIG_MEMZONE
            case MF_ZONES:
                ui_state.zones.page = ZP_OF_SLOT;
                ui_state.zones.zone = 0;
                ui_state.zones.status = NULL;
                state.ui_screen = SETTINGS_ZONES;
                break;
#endif
#ifdef CONFIG_PLACES
            case MF_PLACE:
                _ui_setPlace(slot);
                break;
#endif
            case MF_SAVE:
                if (_ui_memStore(slot, &ui_state.mem_ch, &ui_state.mem_codes)
                    == 0)
                    _ui_memoryStatus("Saved", slot);
                else
                    ui_state.mem_status = "Write failed";
                _ui_memoryToList();
                break;
            default:
                ui_state.edit_mode = true;
                break;
        }
    }
}

/**
 * Menu > Channel edit, the 200 slots kept on the radio (core/memch.h): the
 * slots listed with their names, modes and frequencies; green on one shows
 * what can be done with it: edit it (or a new one), go to it, save the
 * channel in use to it, clear it (green twice). Red goes back a step.
 */
static void _ui_memoryKeys(kbd_msg_t msg, bool *sync_rtx)
{
    uint8_t slot = ui_state.mem_slot;

    // Typing a name: the form's, kept when the form is saved
    if (ui_state.mem_naming) {
        if (msg.keys & KEY_ENTER) {
            _ui_textInputConfirm(ui_state.new_name);
            char *p = ui_state.new_name;
            if (p[0] == '_')
                p[0] = '\0';
            memset(ui_state.mem_ch.name, 0, sizeof(ui_state.mem_ch.name));
            strncpy(ui_state.mem_ch.name, p, MEMCH_NAME_LEN);
            ui_state.mem_naming = false;
        } else if (msg.keys & KEY_ESC) {
            ui_state.mem_naming = false;
        } else if (msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
            _ui_textInputDel(ui_state.new_name);
        } else if (input_isCharPressed(msg)) {
            _ui_textInputKeypad(ui_state.new_name, MEMCH_NAME_LEN, msg, false);
        }
        return;
    }

    if (ui_state.mem_form) {
        _ui_memFormKeys(msg);
        return;
    }

    if (msg.long_press)
        return;

    // A slot's actions
    if (ui_state.mem_actions) {
        uint8_t count = _ui_memoryActionCount(slot);
        if (msg.keys & (KEY_UP | KNOB_LEFT)) {
            if (ui_state.mem_action > 0)
                ui_state.mem_action--;
            ui_state.mem_delete_armed = false;
        } else if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
            if (ui_state.mem_action + 1 < count)
                ui_state.mem_action++;
            ui_state.mem_delete_armed = false;
        } else if (msg.keys & KEY_ESC) {
            _ui_memoryToList();
        } else if (msg.keys & KEY_ENTER) {
            switch (_ui_memoryActionAt(slot, ui_state.mem_action)) {
                case MEM_EDIT:
                    _ui_memFormOpen(slot);
                    break;
                case MEM_GO:
                    _ui_memoryGo(slot, sync_rtx);
                    break;
                case MEM_SAVE: {
                    struct memchCodes codes;
                    _ui_memCodesNow(state.channel.mode, &codes);
                    if (_ui_memStore(slot, &state.channel, &codes) == 0)
                        _ui_memoryStatus("Saved to", slot);
                    else
                        ui_state.mem_status = "Can't save this mode";
                    _ui_memoryToList();
                    break;
                }
                case MEM_DELETE:
                    if (!ui_state.mem_delete_armed) {
                        ui_state.mem_delete_armed = true;
                        break;
                    }
                    if (_ui_memStore(slot, NULL, NULL) == 0)
                        _ui_memoryStatus("Cleared", slot);
                    else
                        ui_state.mem_status = "Write failed";
                    _ui_memoryToList();
                    break;
            }
        }
        return;
    }

    // The list of slots
    ui_state.mem_status = NULL;
    if (msg.keys & (KEY_UP | KNOB_LEFT)) {
        ui_state.mem_slot = (uint8_t)((slot + MEMCH_SLOTS - 1) % MEMCH_SLOTS);
    } else if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
        ui_state.mem_slot = (uint8_t)((slot + 1) % MEMCH_SLOTS);
    } else if (msg.keys & (KEY_STAR | KEY_HASH)) {
        // Ten slots at a time
        int step = (msg.keys & KEY_HASH) ? 10 : -10;
        ui_state.mem_slot = (uint8_t)((slot + MEMCH_SLOTS + step)
                                      % MEMCH_SLOTS);
    } else if (msg.keys & KEY_ENTER) {
        ui_state.mem_actions = true;
        ui_state.mem_action = 0;
        ui_state.mem_delete_armed = false;
    } else if (msg.keys & KEY_ESC) {
        _ui_menuBack(MENU_TOP);
    }
}
#endif

#ifdef CONFIG_MEMZONE
/** Menu > Zones */
static void _ui_zonesOpen(void)
{
    state.ui_screen = SETTINGS_ZONES;
    ui_state.edit_mode = false;
    ui_state.zones.page = ZP_LIST;
    ui_state.zones.status = NULL;
    if (ui_state.zones.zone >= chlist_zoneCount())
        ui_state.zones.zone = 0;
}

/** Type a name: a new zone's, or the one's picked */
static void _ui_zoneName(bool fresh)
{
    ui_state.zones.back = ui_state.zones.page;
    ui_state.zones.page = ZP_NAME;
    ui_state.zones.fresh = fresh;
    ui_state.zones.status = NULL;
    _ui_textInputReset(ui_state.new_name, sizeof(ui_state.new_name));
}

static void _ui_zoneNamed(void)
{
    char *name = ui_state.new_name;
    const uint8_t back = ui_state.zones.back;
    struct memzoneSlots slots;

    _ui_textInputConfirm(name);
    ui_state.zones.page = back;
    if (name[0] == '_' || name[0] == '\0')
        return;
    memset(&slots, 0, sizeof(slots));
    if (!ui_state.zones.fresh)
        memzone_slots(ui_state.zones.zone, &slots);
    const uint8_t zone = ui_state.zones.fresh ? memzone_count()
                                              : ui_state.zones.zone;
    if (memzone_write(zone, name, &slots) != 0) {
        ui_state.zones.status = "Write failed";
        return;
    }
    ui_state.zones.zone = zone;
    if (!ui_state.zones.fresh)
        return;
    /* The list's zones come after it */
    if (state.bank_enabled && state.bank >= zone)
        state.bank++;
#ifdef CONFIG_SIDES
    for (int i = 0; i < 2; i++)
        if (state.settings.sideZone[i] > zone)
            state.settings.sideZone[i]++;
#endif
    if (back == ZP_OF_SLOT) {
        ui_state.zones.ofSlot |= 1ul << zone;
    } else if (memch_count() > 0) {
        /* Its channels next */
        ui_state.zones.page = ZP_CHANNELS;
        ui_state.zones.action = ZA_CHANNELS;
        ui_state.zones.channel = 0;
        ui_state.zones.changed = false;
        ui_state.zones.in = slots;
    }
}

static void _ui_zoneDelete(uint8_t zone)
{
    const struct memPlaces kept = _ui_memPlaces();
    if (memzone_delete(zone) != 0) {
        ui_state.zones.status = "Write failed";
        return;
    }
    /* Those after it moved up */
    if (state.bank_enabled && state.bank == zone)
        state.bank_enabled = false;
    else if (state.bank_enabled && state.bank > zone)
        state.bank--;
#ifdef CONFIG_SIDES
    for (int i = 0; i < 2; i++) {
        uint8_t *of = &state.settings.sideZone[i];
        if (*of == zone + 1)
            *of = 0;
        else if (*of > zone + 1)
            (*of)--;
    }
#endif
    _ui_memPlacesBack(&kept);
    ui_state.zones.status = "Zone deleted";
    ui_state.zones.zone = 0;
}

/** Memory mode in a zone, on its first channel */
static void _ui_keepVfo(void);
static void _ui_zoneGo(uint8_t zone, bool *sync_rtx)
{
    const bool on = state.bank_enabled;
    const uint16_t bank = state.bank;
    if (ui_state.last_main_state == MAIN_VFO)
        _ui_keepVfo();
    state.bank_enabled = true;
    state.bank = zone;
    if (_ui_fsm_loadChannel(0, sync_rtx) != -1) {
        ui_state.last_main_state = MAIN_MEM;
        state.ui_screen = MAIN_MEM;
#ifdef CONFIG_SCAN
        state.dwSide = 0;
#endif
        return;
    }
    state.bank_enabled = on;
    state.bank = bank;
    ui_state.zones.status = "No channels in it";
}

/** Up and down in a list of n */
static bool _ui_zoneMove(kbd_msg_t msg, uint8_t *at, uint8_t n)
{
    if (msg.keys & (KEY_UP | KNOB_LEFT))
        *at = (uint8_t)(*at > 0 ? *at - 1 : n > 0 ? n - 1 : 0);
    else if (msg.keys & (KEY_DOWN | KNOB_RIGHT))
        *at = (uint8_t)(*at + 1 < n ? *at + 1 : 0);
    else
        return false;
    return true;
}

static void _ui_zonesKeys(kbd_msg_t msg, bool *sync_rtx)
{
    const uint8_t zones = memzone_count();
    /* With New zone, while there is room */
    const uint8_t rows = (uint8_t)(zones < MEMZONE_MAX ? zones + 1 : zones);
    uint8_t *zone = &ui_state.zones.zone;

    if (ui_state.zones.page == ZP_NAME) {
        if (msg.keys & KEY_ENTER)
            _ui_zoneNamed();
        else if (msg.keys & KEY_ESC)
            ui_state.zones.page = ui_state.zones.back;
        else if (msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT))
            _ui_textInputDel(ui_state.new_name);
        else if (input_isCharPressed(msg))
            _ui_textInputKeypad(ui_state.new_name, MEMZONE_NAME_LEN, msg,
                                false);
        return;
    }
    if (msg.keys == 0)
        return;
    ui_state.zones.status = NULL;
    if (msg.long_press && !(msg.keys & (KEY_UP | KEY_DOWN)))
        return;

    switch (ui_state.zones.page) {
        case ZP_ACTIONS:
            if (_ui_zoneMove(msg, &ui_state.zones.action, ZA_NUM)) {
                ui_state.zones.armed = false;
            } else if (msg.keys & KEY_ESC) {
                ui_state.zones.page = ZP_LIST;
            } else if (msg.keys & KEY_ENTER) {
                switch (ui_state.zones.action) {
                    case ZA_GO:
                        _ui_zoneGo(*zone, sync_rtx);
                        break;
                    case ZA_CHANNELS:
                        if (memch_count() == 0) {
                            ui_state.zones.status = "No channels saved";
                            break;
                        }
                        ui_state.zones.page = ZP_CHANNELS;
                        ui_state.zones.channel = 0;
                        ui_state.zones.changed = false;
                        memzone_slots(*zone, &ui_state.zones.in);
                        break;
                    case ZA_RENAME:
                        _ui_zoneName(false);
                        break;
                    default:
                        if (!ui_state.zones.armed) {
                            ui_state.zones.armed = true;
                            break;
                        }
                        ui_state.zones.page = ZP_LIST;
                        _ui_zoneDelete(*zone);
                        break;
                }
            }
            break;

        case ZP_CHANNELS:
            if (_ui_zoneMove(msg, &ui_state.zones.channel,
                             (uint8_t)memch_count()))
                break;
            if (msg.keys & KEY_ENTER) {
                const int slot = memch_nth(ui_state.zones.channel);
                if (slot >= 0) {
                    ui_state.zones.in.bits[slot / 8] ^=
                        (uint8_t)(1u << (slot % 8));
                    ui_state.zones.changed = true;
                }
            } else if (msg.keys & KEY_ESC) {
                ui_state.zones.page = ZP_LIST;
                if (!ui_state.zones.changed)
                    break;
                const struct memPlaces kept = _ui_memPlaces();
                char name[MEMZONE_NAME_LEN + 1] = "";
                const char *now = memzone_name(*zone);
                if (now != NULL)
                    strncpy(name, now, MEMZONE_NAME_LEN);
                ui_state.zones.status =
                    memzone_write(*zone, name, &ui_state.zones.in) == 0
                        ? "Saved" : "Write failed";
                _ui_memPlacesBack(&kept);
            }
            break;

        case ZP_OF_SLOT:
            if (_ui_zoneMove(msg, zone, rows))
                break;
            if (msg.keys & KEY_ESC)
                state.ui_screen = SETTINGS_MEMORY; /* Its form */
            else if ((msg.keys & KEY_ENTER) && *zone < zones)
                ui_state.zones.ofSlot ^= 1ul << *zone;
            else if (msg.keys & KEY_ENTER)
                _ui_zoneName(true);
            break;

        default:
            /* The list's zones after them, only to go to */
            if (_ui_zoneMove(msg, zone,
                             (uint8_t)(rows + chlist_zoneCount() - zones)))
                break;
            if (msg.keys & KEY_ESC) {
                _ui_menuBack(MENU_TOP);
            } else if ((msg.keys & KEY_ENTER) && *zone < zones) {
                ui_state.zones.page = ZP_ACTIONS;
                ui_state.zones.action = 0;
                ui_state.zones.armed = false;
            } else if ((msg.keys & KEY_ENTER) && *zone >= rows) {
                _ui_zoneGo((uint8_t)(*zone - rows + zones), sync_rtx);
            } else if (msg.keys & KEY_ENTER) {
                _ui_zoneName(true);
            }
            break;
    }
}
#endif

#ifdef CONFIG_CHLIST_EDIT
/*
 * Menu > Channel list (front panel programming): the channel list edited on
 * the radio (core/chlist_edit.h). The list of channels; green on one shows
 * what can be done with it and with the list (edit, add, delete, move,
 * zones, save, discard, restore the flashed list); its form changes the
 * model at once, and saving writes the whole list and restarts the radio.
 */
extern void _ui_drawChlist(ui_state_t *ui_state);
extern int _ui_chlKeyProto(uint8_t mode);
extern uint8_t _ui_chlKindList(uint8_t *out);
extern bool _ui_chlKindAdds(uint8_t kind);
extern uint8_t _ui_chlContactFields(size_t contact, uint8_t *out);

static const uint8_t chlModes[] = {
    OPMODE_FM, OPMODE_DMR, OPMODE_NXDN, OPMODE_P25, OPMODE_TETRA,
    OPMODE_M17, OPMODE_DSTAR, OPMODE_YSF, OPMODE_DPMR
};

/* Hex typing: 2 and 3 also give a-f when pressed again */
static const char *const hexSyms[12] = {
    "0", "1", "2abc", "3def", "4", "5", "6", "7", "8", "9", "", ""
};
static bool textHexMode;

static long long chlDoneAt;

/** A mode with a transmit side: a TX frequency and RX only */
static bool _ui_chlTransmitsMode(uint8_t mode)
{
    return (mode == OPMODE_FM) || (mode == OPMODE_DMR)
        || (mode == OPMODE_NXDN) || (mode == OPMODE_P25)
        || (mode == OPMODE_DSTAR) || (mode == OPMODE_YSF)
        || (mode == OPMODE_M17)
#ifdef CONFIG_DPMR_TX
        || (mode == OPMODE_DPMR)
#endif
        ;
}

/** Menu > Programming > Channels (the modes), Zones or Contacts (enum
 * programItems) */
static void _ui_chlOpen(uint8_t what)
{
    state.ui_screen = SETTINGS_CHLIST;
    ui_state.chl.page = (what == PG_ZONES) ? CHL_ZONES
                      : (what == PG_CONTACTS) ? CHL_KINDS : CHL_MODES;
    ui_state.chl.back = ui_state.chl.page;
    ui_state.chl.edit = false;
    ui_state.chl.armed = false;
    ui_state.chl.typing = 0;
    ui_state.chl.status = NULL;
    ui_state.chl.top = 0;
    ui_state.chl.zone = 0;
    ui_state.chl.contact = 0;
    ui_state.chl.cpos = 0;
    ui_state.chl.ctop = 0;
    ui_state.chl.pos = 0;
    ui_state.chl.sel = 0;
    if (che_open() != 0) {
        ui_state.chl.status = "List too big to edit";
        ui_state.chl.page = CHL_MODES;
    }
}

/** The channel list page shown: its mode or zone */
static uint16_t _ui_chlViewArg(void)
{
    return (ui_state.chl.page == CHL_LIST) ? ui_state.chl.mode
                                           : ui_state.chl.zone;
}

/** Select the channel at a place of the page's view (kept in range) */
static void _ui_chlViewSelect(size_t pos)
{
    size_t n = _ui_chlViewCount(ui_state.chl.page, _ui_chlViewArg());
    int ch;

    if (pos >= n)
        pos = (n > 0) ? n - 1 : 0;
    ui_state.chl.pos = (uint16_t)pos;
    ch = _ui_chlViewAt(ui_state.chl.page, _ui_chlViewArg(), pos);
    if (ch >= 0)
        ui_state.chl.sel = (uint16_t)ch;
}

/** After the model changed: the channel selected stays in view */
static void _ui_chlViewFollow(void)
{
    _ui_chlViewSelect(ui_state.chl.pos);
}

/** Leave the list pages for the page the editor was opened on */
static void _ui_chlHome(void)
{
    ui_state.chl.page = ui_state.chl.back;
    ui_state.chl.armed = false;
}

/** A mode's key algorithms (enum keyringAlg), None first */
static uint8_t _ui_chlAlgs(uint8_t mode, const uint8_t **list)
{
    static const uint8_t dmr[] = { 0, 2, 8, 3, 7 };
    static const uint8_t nxdn[] = { 0, 1 };
    static const uint8_t p25[] = { 0, 7 };
    static const uint8_t tetra[] = { 0, 4, 5, 6 };

    switch (mode) {
        case OPMODE_DMR:
            *list = dmr;
            return sizeof(dmr);
        case OPMODE_NXDN:
            *list = nxdn;
            return sizeof(nxdn);
        case OPMODE_DPMR: /* The 15-bit scrambler, as NXDN's */
            *list = nxdn;
            return sizeof(nxdn);
        case OPMODE_P25:
            *list = p25;
            return sizeof(p25);
        case OPMODE_TETRA:
            *list = tetra;
            return sizeof(tetra);
        default:
            *list = nxdn;
            return 0;
    }
}

/** Give a channel a key of a kind, with a key that can be changed */
static void _ui_chlSetAlg(size_t ch, uint8_t proto, uint8_t alg)
{
    struct cheKey k;

    che_clearKey(ch, proto);
    if (alg == 0)
        return;
    memset(&k, 0, sizeof(k));
    k.proto = proto;
    k.alg = alg;
    /* Basic Privacy (both), TEA and dPMR's scrambler send no key ID */
    k.keyId = (alg == 2 || alg == 8 || (alg >= 4 && alg <= 6)
               || proto == KEYRING_PROTO_DPMR) ? 0 : 1;
    k.keyLen = (alg == 1) ? 2 : (alg == 2) ? 1 : (alg == 3 || alg == 8) ? 5
             : (alg == 7) ? 32 : 10;
    k.key[(alg == 3 || alg == 8) ? 4 : 0] = (alg <= 3 || alg == 8) ? 1 : 0;
    che_setKey(ch, &k);
}

/** A new channel's fields: a mode's defaults, receive only but for M17 */
static void _ui_chlModeDefaults(struct cheChannel *c, uint8_t mode)
{
    c->mode = mode;
    c->bandwidth = (mode == OPMODE_FM || mode == OPMODE_TETRA
                    || mode == OPMODE_M17) ? 1 : 0;
    c->flags = (mode == OPMODE_M17) ? 0 : CHLIST_RX_ONLY;
    c->rxTone = c->txTone = c->toneFlags = 0;
    c->spare = 0;
    if (mode != OPMODE_FM)
        c->txHz = c->rxHz;
}

/** Change a row of the form one step */
static void _ui_chlFormStep(uint8_t row, int step)
{
    size_t ch = ui_state.chl.sel;
    struct cheChannel *c = che_edit(ch);

    if (c == NULL)
        return;
    switch (row) {
        case CF_MODE: {
            size_t n = sizeof(chlModes), i;
            for (i = 0; i < n && chlModes[i] != c->mode; i++)
                ;
            i = (i < n) ? i : 0;
            for (uint8_t p = 0; p < 5; p++)
                che_clearKey(ch, p);
            _ui_chlModeDefaults(c, chlModes[(i + n + step) % n]);
            break;
        }
        case CF_WIDTH:
            if (c->bandwidth == 0) {
                c->bandwidth = (step > 0) ? 1 : 3;
            } else if (c->bandwidth == 1) {
                c->bandwidth = (step > 0) ? 3 : 0;
            } else {
                c->bandwidth = (step > 0) ? 0 : 1;
            }
            if (c->bandwidth == 3)
                c->flags |= CHLIST_RX_ONLY;
            break;
        case CF_RX_TONE:
        case CF_TX_TONE: {
            bool tx = (row == CF_TX_TONE);
            uint8_t t = tx ? c->txTone : c->rxTone;
            uint8_t dcsBit = tx ? CHLIST_TX_DCS : CHLIST_RX_DCS;
            uint8_t invBit = tx ? CHLIST_TX_DCS_INV : CHLIST_RX_DCS_INV;
            uint16_t count = _ui_tonePickCount();
            uint16_t pos = _ui_tonePickPos((t >> 7) & 1, t & 0x7f,
                                           (c->toneFlags & dcsBit) != 0,
                                           (c->toneFlags & invBit) != 0);
            pos = (uint16_t)((pos + count + step) % count);
            bool on, dcs, inv;
            uint8_t idx;
            _ui_tonePickGet(pos, &on, &idx, &dcs, &inv);
            t = (uint8_t)((on ? 0x80 : 0) | idx);
            c->toneFlags &= (uint8_t)~(dcsBit | invBit);
            c->toneFlags |= (uint8_t)((dcs ? dcsBit : 0) | (inv ? invBit : 0));
            if (tx)
                c->txTone = t;
            else
                c->rxTone = t;
            break;
        }
        case CF_CC:
            if (c->mode == OPMODE_DPMR) {
                /* Settings, then 0 to 63 */
                c->rxTone = (uint8_t)((c->rxTone + 65 + step) % 65);
                break;
            }
            /* The colour code's bits only: the slot received is above them */
            c->rxTone = (uint8_t)((c->rxTone & ~0x1f)
                      | ((CHLIST_DMR_CC(c->rxTone) + 17 + step) % 17));
            break;
        case CF_RS:
            /* Settings, TS1, TS2, both */
            c->rxTone = (uint8_t)((c->rxTone & 0x1f)
                      | (((CHLIST_DMR_RS(c->rxTone) + 4 + step) % 4) << 5));
            break;
        case CF_TS:
            /* Settings, TS1, TS2 */
            c->txTone = (uint8_t)(((c->txTone % 3) + 3 + step) % 3);
            break;
        case CF_RATE: {
            /* NXDN96 goes with the narrow filter, as NXDN_CHANNEL sets */
            bool rxOnly = chlist_rxOnly(c->mode, c->flags);
            c->flags = chlist_withRxOnly(c->mode, c->flags ^ CHLIST_NXDN96,
                                         rxOnly);
            if (c->flags & CHLIST_NXDN96)
                c->bandwidth = 0;
            break;
        }
        case CF_ROLE: {
            int role = (c->flags & CHLIST_CONTROL) ? 1
                     : (c->flags & CHLIST_TRAFFIC) ? 2 : 0;
            role = (role + 3 + step) % 3;
            c->flags &= (uint8_t)~(CHLIST_CONTROL | CHLIST_TRAFFIC);
            if (role != 0)
                c->flags = chlist_withRxOnly(c->mode, c->flags, true)
                         | ((role == 1) ? CHLIST_CONTROL : CHLIST_TRAFFIC);
            break;
        }
        case CF_KEYTYPE: {
            const uint8_t *algs;
            uint8_t n = _ui_chlAlgs(c->mode, &algs);
            int proto = _ui_chlKeyProto(c->mode);
            struct cheKey k;
            if (n == 0 || proto < 0)
                break;
            uint8_t cur = che_key(ch, (uint8_t)proto, &k) ? k.alg : 0;
            uint8_t i = 0;
            while (i < n && algs[i] != cur)
                i++;
            i = (uint8_t)((i + n + step) % n);
            _ui_chlSetAlg(ch, (uint8_t)proto, algs[i]);
            break;
        }
        case CF_RX_ONLY:
            c->flags = chlist_withRxOnly(c->mode, c->flags,
                                         !chlist_rxOnly(c->mode, c->flags));
            break;
        default:
            break;
    }
}

/** The digits typed in a frequency row, as Hz: three before the point */
static uint32_t _ui_chlTypedHz(void)
{
    char d[10] = "000000000";
    size_t n = strlen(ui_state.chl.digits);
    memcpy(d, ui_state.chl.digits, (n > 9) ? 9 : n);
    return (uint32_t)strtoul(d, NULL, 10);
}

/** Take the number typed in a row */
static void _ui_chlTypedApply(void)
{
    size_t ch = ui_state.chl.sel;
    struct cheChannel *c = che_edit(ch);
    const char *d = ui_state.chl.digits;
    unsigned long v;

    if (c == NULL || d[0] == '\0')
        return;
    switch (ui_state.chl.typing) {
        case CF_CC:
            /* 0 ... 15; the list holds it as the number + 1 (0: Settings) */
            v = strtoul(d, NULL, 10);
            if (c->mode == OPMODE_DPMR) {
                /* 0 ... 63 */
                c->rxTone = (uint8_t)((v > 63) ? 64 : v + 1);
                break;
            }
            c->rxTone = (uint8_t)((c->rxTone & ~0x1f)
                      | ((v > 15) ? 16 : v + 1));
            break;
        case CF_RX:
        case CF_TX: {
            uint32_t hz = _ui_chlTypedHz();
            if (!_ui_freq_check_limits(hz)) {
                ui_state.chl.status = "Out of band";
                return;
            }
            if (ui_state.chl.typing == CF_RX) {
                if (c->txHz == c->rxHz || !_ui_chlTransmitsMode(c->mode))
                    c->txHz = hz;
                c->rxHz = hz;
            } else {
                c->txHz = hz;
            }
            break;
        }
        case CF_NAC:
            v = strtoul(d, NULL, 16);
            che_setNac(c, (v > 0xffe) ? 0xffe : (int)v);
            break;
        case CF_TG:
#ifdef CONFIG_DPMR_TX
            if (c->mode == OPMODE_DPMR) {
                /* 0: Settings, as the other numbers */
                v = dpmrTx_parseId(d, true);
                if (v == 0 && strspn(d, "0") != strlen(d)) {
                    ui_state.chl.status = "Not a dPMR ID";
                    return;
                }
                c->toneFlags = (uint8_t)v;
                c->spare = (uint16_t)(v >> 8);
                break;
            }
#endif
            v = strtoul(d, NULL, 10);
            if (v > 65535)
                v = 65535;
            c->rxTone = (uint8_t)v;
            c->txTone = (uint8_t)(v >> 8);
            break;
        case CF_ID:
            v = strtoul(d, NULL, 10);
            if (v > 16777215)
                v = 16777215;
            c->toneFlags = (uint8_t)v;
            c->spare = (uint16_t)(v >> 8);
            break;
        case CF_KEYID: {
            struct cheKey k;
            int proto = _ui_chlKeyProto(c->mode);
            v = strtoul(d, NULL, 10);
            if (proto >= 0 && che_key(ch, (uint8_t)proto, &k)) {
                k.keyId = (uint8_t)((v > 255) ? 255 : v);
                che_setKey(ch, &k);
            }
            break;
        }
        default:
            break;
    }
}

/** Take the key typed: false, and say so, if it is not one */
static bool _ui_chlKeyApply(char *text)
{
    size_t ch = ui_state.chl.sel;
    const struct cheChannel *c = che_get(ch);
    struct cheKey k;
    int proto = (c != NULL) ? _ui_chlKeyProto(c->mode) : -1;

    if (proto < 0 || !che_key(ch, (uint8_t)proto, &k))
        return false;
    size_t len = strlen(text);
    if (len == 0 || text[0] == '_')
        return true;

    bool hex = true, dec = true;
    for (size_t i = 0; i < len; i++) {
        hex &= (text[i] >= '0' && text[i] <= '9')
            || (text[i] >= 'a' && text[i] <= 'f');
        dec &= (text[i] >= '0' && text[i] <= '9');
    }
    unsigned long v = dec ? strtoul(text, NULL, 10) : 0;
    uint8_t key[32] = { 0 };

    switch (k.alg) {
        case 2:
            if (!dec || v < 1 || v > 255 || len > 3)
                return false;
            key[0] = (uint8_t)v;
            break;
        case 1:
            if (!dec || v < 1 || v > 32767 || len > 5)
                return false;
            key[0] = (uint8_t)v;
            key[1] = (uint8_t)(v >> 8);
            break;
        case 8:
            /* Hytera Basic Privacy: 10, 32 or 64 hex digits, as typed */
            if (!hex || (len != 10 && len != 32 && len != 64))
                return false;
            for (size_t i = 0; i < len / 2; i++) {
                char h[3] = { text[2 * i], text[2 * i + 1], '\0' };
                key[i] = (uint8_t)strtoul(h, NULL, 16);
            }
            k.keyLen = (uint8_t)(len / 2);
            break;
        default: {
            size_t want = (k.alg == 3) ? 10 : (k.alg == 7) ? 64 : 20;
            if (!hex || len > want || (k.alg != 3 && len != want))
                return false;
            /* Fewer digits are the low ones, as chlist.py takes them */
            char full[65];
            memset(full, '0', want);
            memcpy(full + want - len, text, len);
            for (size_t i = 0; i < want / 2; i++) {
                char h[3] = { full[2 * i], full[2 * i + 1], '\0' };
                key[i] = (uint8_t)strtoul(h, NULL, 16);
            }
            break;
        }
    }
    memcpy(k.key, key, sizeof(k.key));
    che_setKey(ch, &k);
    return true;
}

/** Start typing a text: its target and what the keypad gives */
static void _ui_chlTextOpen(uint8_t target)
{
    ui_state.chl.page = CHL_TEXT;
    ui_state.chl.text = target;
    textHexMode = (target == CT_KEY);
    _ui_textInputReset(ui_state.chl.buf, sizeof(ui_state.chl.buf));
}

/** The longest text of a target */
static uint8_t _ui_chlTextMax(void)
{
    if (ui_state.chl.text == CT_KEY)
        return 64;
    if (ui_state.chl.text == CT_CONTACT)
        return CHE_CONTACT_NAME_MAX;
    return (ui_state.chl.text == CT_NAME) ? CHE_NAME_MAX : CHE_ZONE_NAME_MAX;
}

/** Where the text page goes back to (and after keeping the text) */
static uint8_t _ui_chlTextBack(uint8_t target)
{
    if (target == CT_CONTACT)
        return CHL_CONTACT;
    return (target >= CT_ZONE_NEW) ? CHL_ZONES : CHL_FORM;
}

/** The text typed, kept; back to where it was asked */
static void _ui_chlTextDone(void)
{
    char *p = ui_state.chl.buf;
    uint8_t target = ui_state.chl.text;

    _ui_textInputConfirm(p);
    textHexMode = false;
    if (target == CT_KEY) {
        ui_state.chl.page = CHL_FORM;
        if (!_ui_chlKeyApply(p))
            ui_state.chl.status = "Not a valid key";
        return;
    }
    if (p[0] == '_')
        p[0] = '\0';
    if (target == CT_CONTACT) {
        ui_state.chl.page = CHL_CONTACT;
        if (p[0] != '\0' && che_contactSetName(ui_state.chl.contact, p) != 0)
            ui_state.chl.status = "Out of room for names";
    } else if (target == CT_NAME) {
        ui_state.chl.page = CHL_FORM;
        if (che_setName(ui_state.chl.sel, p) != 0)
            ui_state.chl.status = "Out of room for names";
    } else {
        ui_state.chl.page = CHL_ZONES;
        if (p[0] == '\0')
            return;
        int r = (target == CT_ZONE_NEW) ? che_zoneAdd(p)
                                        : che_zoneRename(ui_state.chl.zone, p);
        if (r < 0)
            ui_state.chl.status = "No more zones or room";
    }
}

/**
 * Back from a channel's form to the channels of its mode (the form may have
 * changed it)
 */
static void _ui_chlFormLeave(void)
{
    const struct cheChannel *c = che_get(ui_state.chl.sel);
    int pos;

    if (c != NULL)
        ui_state.chl.mode = c->mode;
    ui_state.chl.page = CHL_LIST;
    pos = _ui_chlViewPos(CHL_LIST, ui_state.chl.mode, ui_state.chl.sel);
    ui_state.chl.pos = (uint16_t)((pos > 0) ? pos : 0);
}

/** The channel list's form: up and down choose a row, green changes it */
static void _ui_chlFormKeys(kbd_msg_t msg)
{
    uint8_t rows[CF_NUM];
    uint8_t n = _ui_chlFormRows(ui_state.chl.sel, rows);

    if (n == 0) {
        _ui_chlFormLeave();
        return;
    }
    if (ui_state.chl.row >= n)
        ui_state.chl.row = (uint8_t)(n - 1);
    uint8_t row = rows[ui_state.chl.row];

    // A number being typed
    if (ui_state.chl.typing != 0) {
        size_t len = strlen(ui_state.chl.digits);
        uint8_t t = ui_state.chl.typing;
        const struct cheChannel *tc = che_get(ui_state.chl.sel);
        bool dpmrId = (t == CF_TG) && (tc != NULL) && (tc->mode == OPMODE_DPMR);
        size_t max = dpmrId ? 7 : (t == CF_ID) ? 8 : (t == CF_TG) ? 5
                   : (t == CF_NAC || t == CF_KEYID) ? 3
                   : (t == CF_CC) ? 2 : 9;
        if (msg.keys & KEY_ENTER) {
            _ui_chlTypedApply();
            ui_state.chl.typing = 0;
        } else if (msg.keys & KEY_ESC) {
            ui_state.chl.typing = 0;
        } else if (msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
            if (len > 0)
                ui_state.chl.digits[len - 1] = '\0';
        } else if (input_isNumberPressed(msg) && (len < max)) {
            ui_state.chl.digits[len] = (char)('0' + input_getPressedNumber(msg));
            ui_state.chl.digits[len + 1] = '\0';
        } else if (dpmrId && (msg.keys & KEY_STAR) && (len < max)) {
            /* A talkgroup's wild card, or an All Call's */
            ui_state.chl.digits[len] = '*';
            ui_state.chl.digits[len + 1] = '\0';
        }
        return;
    }

    if (msg.long_press)
        return;

    if (ui_state.chl.edit) {
        if (msg.keys & (KEY_UP | KEY_RIGHT | KNOB_RIGHT))
            _ui_chlFormStep(row, 1);
        else if (msg.keys & (KEY_DOWN | KEY_LEFT | KNOB_LEFT))
            _ui_chlFormStep(row, -1);
        else if (msg.keys & (KEY_ENTER | KEY_ESC))
            ui_state.chl.edit = false;
        return;
    }

    /* A digit on a number's row starts typing it, green not needed first */
    bool numberRow = (row == CF_RX) || (row == CF_TX) || (row == CF_NAC)
                  || (row == CF_TG) || (row == CF_ID) || (row == CF_KEYID)
                  || (row == CF_CC);
    ui_state.chl.status = NULL;
    if (msg.keys & (KEY_UP | KNOB_LEFT)) {
        if (ui_state.chl.row > 0)
            ui_state.chl.row--;
    } else if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
        if (ui_state.chl.row + 1 < n)
            ui_state.chl.row++;
    } else if (msg.keys & KEY_ESC) {
        _ui_chlFormLeave();
    } else if (numberRow && input_isNumberPressed(msg)) {
        ui_state.chl.typing = row;
        ui_state.chl.digits[0] = (char)('0' + input_getPressedNumber(msg));
        ui_state.chl.digits[1] = '\0';
    } else if ((row == CF_TG) && (msg.keys & KEY_STAR)
               && (che_get(ui_state.chl.sel)->mode == OPMODE_DPMR)) {
        ui_state.chl.typing = row;
        strcpy(ui_state.chl.digits, "*");
    } else if (row == CF_KEY && input_isNumberPressed(msg)) {
        /* The key (BP index, hex digits) typed from its row: this digit
         * is the first */
        _ui_chlTextOpen(CT_KEY);
        _ui_textInputKeypad(ui_state.chl.buf, _ui_chlTextMax(), msg, false);
    } else if (msg.keys & KEY_ENTER) {
        switch (row) {
            case CF_NAME:
                _ui_chlTextOpen(CT_NAME);
                break;
            case CF_KEY:
                _ui_chlTextOpen(CT_KEY);
                break;
            case CF_ZONES:
                ui_state.chl.page = CHL_ZTICK;
                ui_state.chl.tick = 0;
                break;
            case CF_RX:
            case CF_TX:
            case CF_NAC:
            case CF_TG:
            case CF_ID:
            case CF_KEYID:
                ui_state.chl.typing = row;
                ui_state.chl.digits[0] = '\0';
                break;
            default:
                ui_state.chl.edit = true;
                break;
        }
    }
}

/**
 * A new channel of the mode on the page, after the one selected (the last of
 * the mode's if none is), like it, receive only
 */
static void _ui_chlAdd(void)
{
    struct cheChannel c;
    const struct cheChannel *like = NULL;
    uint8_t mode = ui_state.chl.mode;
    size_t at = che_count();

    if (_ui_chlViewCount(CHL_LIST, mode) > 0) {
        like = che_get(ui_state.chl.sel);
        if (like != NULL && like->mode != mode)
            like = NULL;
    }
    if (like != NULL) {
        at = ui_state.chl.sel + 1;
    } else {
        /* After the last channel of the mode, else at the end */
        for (size_t i = 0; i < che_count(); i++)
            if (che_get(i)->mode == mode)
                at = i + 1;
    }

    memset(&c, 0, sizeof(c));
    c.name = "New";
    c.rxHz = c.txHz = (like != NULL) ? like->rxHz
                    : (mode == OPMODE_FM) ? 146520000
                    : (mode == OPMODE_TETRA) ? 420000000 : 446000000;
    if (like != NULL) {
        c.zones[0] = like->zones[0];
        c.zones[1] = like->zones[1];
    }
    _ui_chlModeDefaults(&c, mode);
    c.txHz = c.rxHz;
    int i = che_insert(at, &c);
    if (i < 0) {
        ui_state.chl.status = "List is full";
        ui_state.chl.page = CHL_LIST;
        return;
    }
    ui_state.chl.sel = (uint16_t)i;
    ui_state.chl.pos = (uint16_t)_ui_chlViewPos(CHL_LIST, mode, (size_t)i);
    ui_state.chl.page = CHL_FORM;
    ui_state.chl.row = 0;
    ui_state.chl.typing = 0;
    ui_state.chl.edit = false;
}

/** Back to the list of contacts, on the one edited */
static void _ui_chlContactLeave(void)
{
    int kind = che_contactKind(ui_state.chl.contact);

    // Still there: its type may have changed, and its place with its ID
    if (kind >= 0) {
        ui_state.chl.ckind = (uint8_t)kind;
        ui_state.chl.cpos = (uint16_t)che_contactKindPos(ui_state.chl.contact);
    }
    ui_state.chl.page = CHL_CONTACTS;
    ui_state.chl.armed = false;
    ui_state.chl.typing = 0;
}

/** The ID typed in a contact's form, kept if it is free */
static void _ui_chlContactIdApply(void)
{
    unsigned long id = strtoul(ui_state.chl.digits, NULL, 10);
    int r;

    if (ui_state.chl.digits[0] == '\0')
        return;
    r = che_contactSetId(ui_state.chl.contact,
                         (id > CHE_DMR_ID_MAX) ? 0 : (uint32_t)id);
    if (r >= 0)
        ui_state.chl.contact = (uint16_t)r;
    else if (r == -3)
        ui_state.chl.status = (id == 0 || id > CHE_DMR_ID_MAX)
                            ? "ID 1 to 16777215" : "ID already listed";
}

/** A contact's form: up and down choose a row, green changes it */
static void _ui_chlContactKeys(kbd_msg_t msg)
{
    uint8_t fields[CC_NUM] = { 0 };
    uint8_t n = _ui_chlContactFields(ui_state.chl.contact, fields);

    if (n == 0) {
        _ui_chlContactLeave();
        return;
    }
    if (ui_state.chl.row >= n)
        ui_state.chl.row = (uint8_t)(n - 1);
    uint8_t row = fields[ui_state.chl.row];
    int kind = che_contactKind(ui_state.chl.contact);

    // An ID being typed
    if (ui_state.chl.typing != 0) {
        size_t len = strlen(ui_state.chl.digits);
        if (msg.keys & KEY_ENTER) {
            _ui_chlContactIdApply();
            ui_state.chl.typing = 0;
        } else if (msg.keys & KEY_ESC) {
            ui_state.chl.typing = 0;
        } else if (msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
            if (len > 0)
                ui_state.chl.digits[len - 1] = '\0';
        } else if (input_isNumberPressed(msg) && (len < 8)) {
            ui_state.chl.digits[len] = (char)('0' + input_getPressedNumber(msg));
            ui_state.chl.digits[len + 1] = '\0';
        }
        return;
    }

    if (msg.long_press)
        return;

    bool idRow = (row == CC_ID) && _ui_chlKindAdds((uint8_t)kind);
    ui_state.chl.status = NULL;
    if (row != CC_DELETE)
        ui_state.chl.armed = false;
    if (msg.keys & (KEY_UP | KNOB_LEFT)) {
        if (ui_state.chl.row > 0)
            ui_state.chl.row--;
        ui_state.chl.armed = false;
    } else if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
        if (ui_state.chl.row + 1 < n)
            ui_state.chl.row++;
        ui_state.chl.armed = false;
    } else if (msg.keys & KEY_ESC) {
        _ui_chlContactLeave();
    } else if (idRow && input_isNumberPressed(msg)) {
        ui_state.chl.typing = CC_ID + 1;
        ui_state.chl.digits[0] = (char)('0' + input_getPressedNumber(msg));
        ui_state.chl.digits[1] = '\0';
    } else if (msg.keys & KEY_ENTER) {
        switch (row) {
            case CC_NAME:
                _ui_chlTextOpen(CT_CONTACT);
                break;
            case CC_ID:
                if (idRow) {
                    ui_state.chl.typing = CC_ID + 1;
                    ui_state.chl.digits[0] = '\0';
                }
                break;
            case CC_TYPE:
                che_tetraSetIssi(ui_state.chl.contact, kind != CHE_CT_ISSI);
                break;
            default:
                if (!ui_state.chl.armed) {
                    ui_state.chl.armed = true;
                } else {
                    // To the list, on the one after it or New contact
                    int pos = che_contactKindPos(ui_state.chl.contact);
                    che_contactDelete(ui_state.chl.contact);
                    _ui_chlContactLeave();
                    ui_state.chl.ckind = (uint8_t)kind;
                    ui_state.chl.cpos = (uint16_t)pos;
                    ui_state.chl.status = "Deleted";
                }
                break;
        }
    }
}

/** A new contact of the kind shown, "New" with the lowest ID not listed, to
 * be edited */
static void _ui_chlContactAdd(void)
{
    uint8_t kind = ui_state.chl.ckind;
    uint32_t id = 1;
    int i;

    if (kind == CHE_CT_DMR) {
        while (che_contactFind(id) >= 0)
            id++;
        i = che_contactInsert(id, "New");
    } else {
        while (che_tetraHas(id))
            id++;
        i = che_tetraInsert(id, kind == CHE_CT_ISSI, "New");
    }
    if (i < 0) {
        ui_state.chl.status = (i == -1) ? "List is full"
                                        : "Out of room for names";
        return;
    }
    ui_state.chl.contact = (uint16_t)i;
    ui_state.chl.page = CHL_CONTACT;
    ui_state.chl.row = 0;
    ui_state.chl.typing = 0;
    ui_state.chl.armed = false;
}

static void _ui_chlSaveStart(void)
{
    if (!che_dirty()) {
        ui_state.chl.status = "No changes";
        _ui_chlHome();
        return;
    }
    ui_state.chl.page = CHL_SAVING;
    ui_state.chl.drawn = false;
    ui_state.chl.restored = false;
}

/** Back from the first page: out of the menu, asking first if edited */
static void _ui_chlLeave(void)
{
    if (che_dirty()) {
        ui_state.chl.page = CHL_EXIT;
        ui_state.chl.exitSel = 0;
    } else {
        _ui_menuBack(MENU_PROGRAM);
    }
}

/** One of the list's own actions (enum chlistTop) */
static void _ui_chlTopAction(uint8_t action)
{
    if (action == CHT_RESTORE && !ui_state.chl.armed) {
        ui_state.chl.armed = true;
        return;
    }
    ui_state.chl.armed = false;
    switch (action) {
        case CHT_SAVE:
            _ui_chlSaveStart();
            break;
        case CHT_DISCARD:
            che_discard();
            ui_state.chl.sel = 0;
            ui_state.chl.zone = 0;
            ui_state.chl.contact = 0;
            ui_state.chl.cpos = 0;
            ui_state.chl.ctop = 0;
            ui_state.chl.top = 0;
            ui_state.chl.status = "Edits discarded";
            break;
        default:
            ui_state.chl.page = CHL_SAVING;
            ui_state.chl.drawn = false;
            ui_state.chl.restored = true;
            break;
    }
}

/**
 * Writing the list, once its page has been drawn (called from the FSM
 * update); then, for a moment, the result and the restart that uses it.
 */
static void _ui_chlTick(void)
{
    if (state.ui_screen != SETTINGS_CHLIST)
        return;
    if (ui_state.chl.page == CHL_SAVING && ui_state.chl.drawn) {
        int r;
        if (ui_state.chl.restored) {
            r = che_restore();
        } else {
            r = che_save();
#ifdef CONFIG_CHEDITS
            /* Their width and tones are in the list now */
            if (r == 0)
                chedits_clearList();
#endif
        }
        ui_state.chl.result = (int8_t)r;
        ui_state.chl.page = CHL_DONE;
        chlDoneAt = getTick();
        redraw_needed = true;
    } else if (ui_state.chl.page == CHL_DONE && ui_state.chl.result == 0
               && (getTick() - chlDoneAt) > 1500) {
        che_restart();
    }
}

static void _ui_chlKeys(kbd_msg_t msg)
{
    uint16_t sel = ui_state.chl.sel;

    // Text being typed: a name, a key or a zone's name
    if (ui_state.chl.page == CHL_TEXT) {
        if (msg.keys & KEY_ENTER) {
            _ui_chlTextDone();
        } else if (msg.keys & KEY_ESC) {
            textHexMode = false;
            ui_state.chl.page = _ui_chlTextBack(ui_state.chl.text);
        } else if (msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
            _ui_textInputDel(ui_state.chl.buf);
        } else if (input_isCharPressed(msg)) {
            _ui_textInputKeypad(ui_state.chl.buf, _ui_chlTextMax(), msg, false);
        }
        return;
    }

    if (ui_state.chl.page == CHL_FORM) {
        _ui_chlFormKeys(msg);
        return;
    }
    if (ui_state.chl.page == CHL_CONTACT) {
        _ui_chlContactKeys(msg);
        return;
    }

    if (msg.long_press)
        return;

    bool up = (msg.keys & (KEY_UP | KNOB_LEFT)) != 0;
    bool down = (msg.keys & (KEY_DOWN | KNOB_RIGHT)) != 0;

    switch (ui_state.chl.page) {
        case CHL_SAVING:
            return;
        case CHL_DONE:
            if (ui_state.chl.result != 0 && (msg.keys & (KEY_ENTER | KEY_ESC)))
                _ui_chlHome();
            return;
        case CHL_EXIT:
            if (up && ui_state.chl.exitSel > 0)
                ui_state.chl.exitSel--;
            else if (down && ui_state.chl.exitSel < 2)
                ui_state.chl.exitSel++;
            else if (msg.keys & KEY_ESC)
                _ui_chlHome();
            else if (msg.keys & KEY_ENTER) {
                switch (ui_state.chl.exitSel) {
                    case 0:
                        _ui_chlSaveStart();
                        break;
                    case 1:
                        che_discard();
                        ui_state.chl.sel = 0;
                        _ui_chlHome();
                        _ui_menuBack(MENU_PROGRAM);
                        break;
                    default:
                        _ui_chlHome();
                        break;
                }
            }
            return;
        case CHL_MODES: {
            uint8_t modes[CHL_MODES_MAX];
            uint8_t nm = _ui_chlModeList(modes);
            uint16_t rows = (uint16_t)(nm + CHT_NUM);

            ui_state.chl.status = NULL;
            if (ui_state.chl.top >= rows)
                ui_state.chl.top = 0;
            if (up && ui_state.chl.top > 0) {
                ui_state.chl.top--;
                ui_state.chl.armed = false;
            } else if (down && ui_state.chl.top + 1 < rows) {
                ui_state.chl.top++;
                ui_state.chl.armed = false;
            } else if (msg.keys & KEY_ESC) {
                _ui_chlLeave();
            } else if (msg.keys & KEY_ENTER) {
                if (ui_state.chl.top < nm) {
                    ui_state.chl.mode = modes[ui_state.chl.top];
                    ui_state.chl.page = CHL_LIST;
                    ui_state.chl.pos = 0;
                    _ui_chlViewSelect(0);
                } else {
                    _ui_chlTopAction(ui_state.chl.top - nm);
                }
            }
            return;
        }
        case CHL_ZTICK: {
            uint16_t zc = (uint16_t)che_zoneCount();
            if (up && ui_state.chl.tick > 0)
                ui_state.chl.tick--;
            else if (down && ui_state.chl.tick + 1 < zc)
                ui_state.chl.tick++;
            else if (msg.keys & KEY_ESC)
                ui_state.chl.page = CHL_FORM;
            else if ((msg.keys & KEY_ENTER) && ui_state.chl.tick < zc)
                che_setZone(sel, ui_state.chl.tick,
                            !che_inZone(sel, ui_state.chl.tick));
            return;
        }
        case CHL_ZONES: {
            uint16_t zc = (uint16_t)che_zoneCount();
            uint16_t rows = (uint16_t)(zc + 1 + CHT_NUM);
            ui_state.chl.status = NULL;
            if (ui_state.chl.zone >= rows)
                ui_state.chl.zone = 0;
            if (up && ui_state.chl.zone > 0) {
                ui_state.chl.zone--;
                ui_state.chl.armed = false;
            } else if (down && ui_state.chl.zone + 1 < rows) {
                ui_state.chl.zone++;
                ui_state.chl.armed = false;
            } else if (msg.keys & KEY_ESC) {
                _ui_chlLeave();
            } else if (msg.keys & KEY_ENTER) {
                if (ui_state.chl.zone > zc) {
                    _ui_chlTopAction(ui_state.chl.zone - zc - 1);
                } else if (ui_state.chl.zone == zc) {
                    _ui_chlTextOpen(CT_ZONE_NEW);
                } else {
                    ui_state.chl.page = CHL_ZONE_ACTIONS;
                    ui_state.chl.zaction = 0;
                    ui_state.chl.armed = false;
                }
            }
            return;
        }
        case CHL_KINDS: {
            uint8_t kinds[CHE_CT_NUM];
            uint8_t nk = _ui_chlKindList(kinds);
            uint8_t rows = (uint8_t)(nk + CHT_NUM);
            ui_state.chl.status = NULL;
            if (ui_state.chl.ctop >= rows)
                ui_state.chl.ctop = 0;
            if (up && ui_state.chl.ctop > 0) {
                ui_state.chl.ctop--;
                ui_state.chl.armed = false;
            } else if (down && ui_state.chl.ctop + 1 < rows) {
                ui_state.chl.ctop++;
                ui_state.chl.armed = false;
            } else if (msg.keys & KEY_ESC) {
                _ui_chlLeave();
            } else if (msg.keys & KEY_ENTER) {
                if (ui_state.chl.ctop < nk) {
                    ui_state.chl.ckind = kinds[ui_state.chl.ctop];
                    ui_state.chl.page = CHL_CONTACTS;
                    ui_state.chl.cpos = 0;
                } else {
                    _ui_chlTopAction(ui_state.chl.ctop - nk);
                }
            }
            return;
        }
        case CHL_CONTACTS: {
            uint8_t kind = ui_state.chl.ckind;
            uint16_t cc = (uint16_t)che_contactKindCount(kind);
            uint16_t rows = (uint16_t)(cc + (_ui_chlKindAdds(kind) ? 1 : 0));
            ui_state.chl.status = NULL;
            if (ui_state.chl.cpos >= rows)
                ui_state.chl.cpos = 0;
            if (up && ui_state.chl.cpos > 0) {
                ui_state.chl.cpos--;
            } else if (down && ui_state.chl.cpos + 1 < rows) {
                ui_state.chl.cpos++;
            } else if (msg.keys & (KEY_STAR | KEY_HASH)) {
                // Ten at a time
                long p = (long)ui_state.chl.cpos
                       + ((msg.keys & KEY_HASH) ? 10 : -10);
                if (p >= (long)rows)
                    p = (long)rows - 1;
                if (p < 0)
                    p = 0;
                ui_state.chl.cpos = (uint16_t)p;
            } else if (msg.keys & KEY_ESC) {
                ui_state.chl.page = CHL_KINDS;
            } else if (msg.keys & KEY_ENTER) {
                int c = che_contactKindAt(kind, ui_state.chl.cpos);
                if (c >= 0) {
                    ui_state.chl.contact = (uint16_t)c;
                    ui_state.chl.page = CHL_CONTACT;
                    ui_state.chl.row = 0;
                    ui_state.chl.typing = 0;
                    ui_state.chl.armed = false;
                } else if (_ui_chlKindAdds(kind)) {
                    _ui_chlContactAdd();
                }
            }
            return;
        }
        case CHL_ZONE_ACTIONS:
            if (up && ui_state.chl.zaction > 0) {
                ui_state.chl.zaction--;
                ui_state.chl.armed = false;
            } else if (down && ui_state.chl.zaction + 1 < CHZ_NUM) {
                ui_state.chl.zaction++;
                ui_state.chl.armed = false;
            } else if (msg.keys & KEY_ESC) {
                ui_state.chl.page = CHL_ZONES;
                ui_state.chl.armed = false;
            } else if (msg.keys & KEY_ENTER) {
                switch (ui_state.chl.zaction) {
                    case CHZ_RENAME:
                        _ui_chlTextOpen(CT_ZONE_NAME);
                        break;
                    case CHZ_CHANNELS:
                    case CHZ_ADD:
                        ui_state.chl.page = (ui_state.chl.zaction == CHZ_ADD)
                                                ? CHL_ZADD : CHL_ZCHAN;
                        ui_state.chl.pos = 0;
                        ui_state.chl.armed = false;
                        _ui_chlViewSelect(0);
                        break;
                    default:
                        if (!ui_state.chl.armed) {
                            ui_state.chl.armed = true;
                        } else {
                            che_zoneDelete(ui_state.chl.zone);
                            ui_state.chl.armed = false;
                            ui_state.chl.page = CHL_ZONES;
                            if (ui_state.chl.zone > che_zoneCount())
                                ui_state.chl.zone = (uint16_t)che_zoneCount();
                        }
                        break;
                }
            }
            return;
        case CHL_ZCHAN:
        case CHL_ZADD: {
            bool in = (ui_state.chl.page == CHL_ZCHAN);
            size_t n = _ui_chlViewCount(ui_state.chl.page, ui_state.chl.zone);

            ui_state.chl.status = NULL;
            if (up && n > 0) {
                ui_state.chl.armed = false;
                _ui_chlViewSelect((ui_state.chl.pos + n - 1) % n);
            } else if (down && n > 0) {
                ui_state.chl.armed = false;
                _ui_chlViewSelect((ui_state.chl.pos + 1) % n);
            } else if (msg.keys & KEY_ESC) {
                ui_state.chl.page = CHL_ZONE_ACTIONS;
                ui_state.chl.armed = false;
            } else if ((msg.keys & KEY_ENTER) && n > 0) {
                /* Out of the zone after a second green; in at once */
                if (in && !ui_state.chl.armed) {
                    ui_state.chl.armed = true;
                    ui_state.chl.status = "Green again: remove";
                } else {
                    che_setZone(ui_state.chl.sel, ui_state.chl.zone, !in);
                    ui_state.chl.armed = false;
                    _ui_chlViewSelect(ui_state.chl.pos);
                }
            }
            return;
        }
        case CHL_ACTIONS:
            if (up && ui_state.chl.action > 0) {
                ui_state.chl.action--;
                ui_state.chl.armed = false;
            } else if (down && ui_state.chl.action + 1 < CHA_NUM) {
                ui_state.chl.action++;
                ui_state.chl.armed = false;
            } else if (msg.keys & KEY_ESC) {
                ui_state.chl.page = CHL_LIST;
                ui_state.chl.armed = false;
            } else if (msg.keys & KEY_ENTER) {
                bool two = (ui_state.chl.action == CHA_DELETE);
                if (two && !ui_state.chl.armed) {
                    ui_state.chl.armed = true;
                    return;
                }
                ui_state.chl.armed = false;
                ui_state.chl.status = NULL;
                switch (ui_state.chl.action) {
                    case CHA_EDIT:
                        ui_state.chl.page = CHL_FORM;
                        ui_state.chl.row = 0;
                        ui_state.chl.typing = 0;
                        ui_state.chl.edit = false;
                        break;
                    case CHA_ADD:
                        _ui_chlAdd();
                        break;
                    case CHA_DELETE:
                        che_delete(sel);
                        ui_state.chl.status = "Deleted";
                        ui_state.chl.page = CHL_LIST;
                        _ui_chlViewFollow();
                        break;
                    case CHA_UP:
                    case CHA_DOWN: {
                        /* Past the channel of the same mode before or after
                         * it: the mode's order changes, the others' do not */
                        int dir = (ui_state.chl.action == CHA_UP) ? -1 : 1;
                        size_t pos = ui_state.chl.pos;
                        size_t n = _ui_chlViewCount(CHL_LIST, ui_state.chl.mode);
                        if ((dir < 0 && pos == 0) || (dir > 0 && pos + 1 >= n))
                            break;
                        int other = _ui_chlViewAt(CHL_LIST, ui_state.chl.mode,
                                                  (size_t)((int)pos + dir));
                        if (other >= 0 && che_swap(sel, (size_t)other) == 0) {
                            ui_state.chl.sel = (uint16_t)other;
                            ui_state.chl.pos = (uint16_t)((int)pos + dir);
                        }
                        break;
                    }
                }
            }
            return;
        default:
            break;
    }

    // The channels of a mode
    size_t n = _ui_chlViewCount(CHL_LIST, ui_state.chl.mode);
    ui_state.chl.status = NULL;
    if (up && n > 0) {
        _ui_chlViewSelect((ui_state.chl.pos + n - 1) % n);
    } else if (down && n > 0) {
        _ui_chlViewSelect((ui_state.chl.pos + 1) % n);
    } else if ((msg.keys & (KEY_STAR | KEY_HASH)) && n > 0) {
        // Ten at a time
        long step = (msg.keys & KEY_HASH) ? 10 : -10;
        long p = (long)ui_state.chl.pos + step;
        if (p < 0)
            p = 0;
        if (p >= (long)n)
            p = (long)n - 1;
        _ui_chlViewSelect((size_t)p);
    } else if (msg.keys & KEY_ENTER) {
        if (n == 0) {
            _ui_chlAdd();
        } else {
            ui_state.chl.page = CHL_ACTIONS;
            ui_state.chl.action = 0;
            ui_state.chl.armed = false;
        }
    } else if (msg.keys & KEY_ESC) {
        ui_state.chl.page = CHL_MODES;
    }
}
#endif /* CONFIG_CHLIST_EDIT */

/** The main screen after a frequency was typed: A's, which can be a memory
 * channel when the frequency is B's or C's */
static uint8_t _ui_typedBack(void)
{
#ifdef CONFIG_SIDES
    if (state.dwSide != 0 && ui_state.last_main_state == MAIN_MEM)
        return MAIN_MEM;
#endif
    return MAIN_VFO;
}

#ifdef CONFIG_UI_FM_SCREEN
/**
 * Take the frequency typed in the VFO, the digits not typed as 0: receive
 * on it, transmit with the repeater shift the VFO had (none if that is out
 * of band). No separate transmit frequency to type.
 */
static void _ui_fsm_applyVfoFreq(bool *sync_rtx)
{
    state.ui_screen = _ui_typedBack();
    if(ui_state.input_position == 0)
        return;

    freq_t rx = ui_state.new_rx_frequency;
    if(!_ui_freq_check_limits(rx))
    {
        vp_announceError(vpqInit);
        vp_play();
        return;
    }

#ifdef CONFIG_SCAN
    if(_ui_dwVfoOther())
    {
        // Typed on Dual-Watch's B side: B's frequency
        _ui_dwSetFreq(state.dwSide, rx);
        *sync_rtx = true;
        vp_announceFrequencies(rx, rx, vpqInit);
        vp_play();
        return;
    }
#endif

    int32_t shift = (int32_t)(state.channel.tx_frequency
                              - state.channel.rx_frequency);
    freq_t tx = rx + shift;
    if(!_ui_freq_check_limits(tx))
        tx = rx;
    freq_t from = state.channel.rx_frequency;
    state.channel.rx_frequency = rx;
    state.channel.tx_frequency = tx;
    airBand_follow(&state.channel, from);
    *sync_rtx = true;
    vp_announceFrequencies(rx, tx, vpqInit);
    vp_play();
}
#endif

static void _ui_fsm_insertVFONumber(kbd_msg_t msg, bool *sync_rtx)
{
    // Advance input position
    ui_state.input_position += 1;
    // clear any prompts in progress.
    vp_flush();
    // Save pressed number to calculate frequency and show in GUI
    ui_state.input_number = input_getPressedNumber(msg);
    // queue the digit just pressed.
    vp_queueInteger(ui_state.input_number);
    // queue  point if user has entered three digits.
    if (ui_state.input_position == 3)
        vp_queuePrompt(PROMPT_POINT);

    if(ui_state.input_set == SET_RX)
    {
        if(ui_state.input_position == 1)
            ui_state.new_rx_frequency = 0;
        // Calculate portion of the new RX frequency
        ui_state.new_rx_frequency = _ui_freq_add_digit(ui_state.new_rx_frequency,
                                                       ui_state.input_position,
                                                       ui_state.input_number);
        #ifdef CONFIG_UI_FM_SCREEN
        if(ui_state.input_position >= FREQ_DIGITS)
        {
            _ui_fsm_applyVfoFreq(sync_rtx);
            return;
        }
        #endif
        if(ui_state.input_position >= FREQ_DIGITS)
        {// queue the rx freq just completed.
            vp_queueFrequency(ui_state.new_rx_frequency);
            /// now queue tx as user has changed fields.
            vp_queuePrompt(PROMPT_TRANSMIT);
            // Switch to TX input
            ui_state.input_set = SET_TX;
            // Reset input position
            ui_state.input_position = 0;
            // Reset TX frequency
            ui_state.new_tx_frequency = 0;
        }
    }
    else if(ui_state.input_set == SET_TX)
    {
        if(ui_state.input_position == 1)
            ui_state.new_tx_frequency = 0;
        // Calculate portion of the new TX frequency
        ui_state.new_tx_frequency = _ui_freq_add_digit(ui_state.new_tx_frequency,
                                                       ui_state.input_position,
                                                       ui_state.input_number);
        if(ui_state.input_position >= FREQ_DIGITS)
        {
            // Save both inserted frequencies
            if(_ui_freq_check_limits(ui_state.new_rx_frequency) &&
               _ui_freq_check_limits(ui_state.new_tx_frequency))
            {
#ifdef CONFIG_SCAN
                if (_ui_dwVfoOther())
                    _ui_dwSetFreq(state.dwSide, ui_state.new_rx_frequency);
                else
#endif
                {
                freq_t from = state.channel.rx_frequency;
                state.channel.rx_frequency = ui_state.new_rx_frequency;
                state.channel.tx_frequency = ui_state.new_tx_frequency;
                airBand_follow(&state.channel, from);
                }
                *sync_rtx = true;
                // play is called at end.
                vp_announceFrequencies(state.channel.rx_frequency,
                                       state.channel.tx_frequency, vpqInit);
            }

            state.ui_screen = _ui_typedBack();
        }
    }

    vp_play();
}

#ifdef CONFIG_SCREEN_BRIGHTNESS
static void _ui_changeBrightness(int variation)
{
    state.settings.brightness += variation;

    // Max value for brightness is 100, min value is set to 5 to avoid complete
    //  display shutdown.
    if(state.settings.brightness > 100) state.settings.brightness = 100;
    if(state.settings.brightness < 5)   state.settings.brightness = 5;

    display_setBacklightLevel(state.settings.brightness);
}
#endif

#ifdef CONFIG_SCREEN_CONTRAST
static void _ui_changeContrast(int variation)
{
    if(variation >= 0)
        state.settings.contrast =
        (255 - state.settings.contrast < variation) ? 255 : state.settings.contrast + variation;
    else
        state.settings.contrast =
        (state.settings.contrast < -variation) ? 0 : state.settings.contrast + variation;

    display_setContrast(state.settings.contrast);
}
#endif

static void _ui_changeTimer(int variation)
{
    if ((state.settings.display_timer == TIMER_OFF && variation < 0) ||
        (state.settings.display_timer == TIMER_1H && variation > 0))
    {
        return;
    }

    state.settings.display_timer += variation;
}

static uint8_t _ui_dimPercent(void);

/**
 * The dim level one step up or down: 5, 10, 20 ... 90 %. A level typed in
 * between goes to the next step that way.
 *
 * @param dir: +1 or -1.
 */
static void _ui_changeDimLevel(int dir)
{
    int pct = _ui_dimPercent();
    if (dir > 0)
        pct = (pct < 10) ? 10 : (pct / DIM_LEVEL_STEP + 1) * DIM_LEVEL_STEP;
    else if (pct <= 10)
        pct = DIM_LEVEL_MIN;
    else
        pct = ((pct - 1) / DIM_LEVEL_STEP) * DIM_LEVEL_STEP;
    if (pct < DIM_LEVEL_MIN)
        pct = DIM_LEVEL_MIN;
    if (pct > DIM_LEVEL_MAX)
        pct = DIM_LEVEL_MAX;
    state.settings.dimLevel = (uint8_t)pct;
}

static void _ui_changeDimTimer(int variation)
{
    if ((state.settings.dimTimer == TIMER_OFF && variation < 0) ||
        (state.settings.dimTimer == TIMER_1H && variation > 0))
    {
        return;
    }

    state.settings.dimTimer += variation;
}

static void _ui_changeMacroLatch(bool newVal)
{
    state.settings.macroMenuLatch = newVal ? 1 : 0;
    vp_announceSettingsOnOffToggle(&currentLanguage->macroLatching,
                                   vp_getVoiceLevelQueueFlags(),
                                   state.settings.macroMenuLatch);
}

#ifdef CONFIG_M17
static inline void _ui_changeM17Can(int variation)
{
    uint8_t can = state.settings.m17_can;
    state.settings.m17_can = (can + variation) % 16;
}
#endif

static void _ui_changeVoiceLevel(int variation)
{
    if ((state.settings.vpLevel == vpNone && variation < 0) ||
        (state.settings.vpLevel == vpHigh && variation > 0))
        {
            return;
        }

    state.settings.vpLevel += variation;

    // Force these flags to ensure the changes are spoken for levels 1 through 3.
    enum vpQueueFlags flags = vpqInit
                         | vpqAddSeparatingSilence
                         | vpqPlayImmediately;

    if (!vp_isPlaying())
    {
        flags |= vpqIncludeDescriptions;
    }

    vp_announceSettingsVoiceLevel(flags);
}

static void _ui_changePhoneticSpell(bool newVal)
{
    state.settings.vpPhoneticSpell = newVal ? 1 : 0;

    vp_announceSettingsOnOffToggle(&currentLanguage->phonetic,
                                   vp_getVoiceLevelQueueFlags(),
                                   state.settings.vpPhoneticSpell);
}

/**
 * The time of a display timer setting, in ms, or 0 for off.
 */
static long long _ui_timerMs(uint8_t timer)
{
    if (timer == TIMER_OFF)
        return 0;
    if (timer <= TIMER_30S)
        return 5000LL * timer;
    if (timer <= TIMER_5M)
        return 60000LL * (timer - (TIMER_1M - 1));
    if (timer <= TIMER_45M)
        return 60000LL * 15 * (timer - (TIMER_15M - 1));
    return 60LL * 60 * 1000;
}

bool _ui_checkStandby(long long time_since_last_event)
{
    if (standby)
    {
        return false;
    }

    long long ms = _ui_timerMs(state.settings.display_timer);
    return (ms != 0) && (time_since_last_event >= ms);
}

/**
 * The display is dimmed after the dim timer, when that comes before standby.
 */
static bool _ui_checkDim(long long time_since_last_event)
{
    if (standby || dimmed)
        return false;

    long long ms = _ui_timerMs(state.settings.dimTimer);
    return (ms != 0) && (time_since_last_event >= ms);
}

/** The dim level set, % of the brightness */
static uint8_t _ui_dimPercent(void)
{
    uint8_t pct = state.settings.dimLevel;
    return (pct == 0) ? DIM_LEVEL_DEFAULT : pct;
}

/**
 * The dimmed backlight: the dim level of the brightness set, at least 5%.
 */
static uint8_t _ui_dimLevel()
{
    uint8_t level = (uint8_t)(state.settings.brightness * _ui_dimPercent()
                              / 100);
    return (level < 5) ? 5 : level;
}

static void _ui_enterDim()
{
    dimmed = true;
    if (_ui_dimLevel() < state.settings.brightness)
        display_setBacklightLevel(_ui_dimLevel());
}

static void _ui_enterStandby()
{
    if(standby)
        return;

    standby = true;
    dimmed = false;
    redraw_needed = false;
    display_setBacklightLevel(0);
}

static bool _ui_exitStandby(long long now)
{
    last_event_tick = now;

    // A dimmed display is lit again, and the key still acts
    if (dimmed)
    {
        dimmed = false;
        display_setBacklightLevel(state.settings.brightness);
    }

    if(!standby)
        return false;

    standby = false;
    redraw_needed = true;
    display_setBacklightLevel(state.settings.brightness);

    return true;
}

// TODO: find a better home for this function
int _ui_handleToneSelectScroll(bool direction_up)
{
    bool tone_tx_enable = state.channel.fm.txToneEn;
    bool tone_rx_enable = state.channel.fm.rxToneEn;
    uint8_t tone_flags = tone_tx_enable << 1 | tone_rx_enable;

    if(direction_up)
        tone_flags++;
    else
        tone_flags--;

    tone_flags %= 4;
    tone_tx_enable = tone_flags >> 1;
    tone_rx_enable = tone_flags & 1;
    state.channel.fm.txToneEn = tone_tx_enable;
    state.channel.fm.rxToneEn = tone_rx_enable;

    return 1;
}

/* The radio modes built in, in the order a long 5 goes through them */
static const uint8_t uiModes[] = {
        OPMODE_FM,
        #ifdef CONFIG_M17
        OPMODE_M17,
        #endif
        #ifdef CONFIG_TETRA
        OPMODE_TETRA,
        #endif
        #ifdef CONFIG_DMR_RX
        OPMODE_DMR,
        #endif
        #ifdef CONFIG_NXDN_RX
        OPMODE_NXDN,
        #endif
        #ifdef CONFIG_P25_RX
        OPMODE_P25,
        #endif
        #ifdef CONFIG_DSTAR
        OPMODE_DSTAR,
        #endif
        #ifdef CONFIG_YSF
        OPMODE_YSF,
        #endif
        #ifdef CONFIG_DPMR
        OPMODE_DPMR,
        #endif
};
#define UI_MODE_COUNT (sizeof(uiModes) / sizeof(uiModes[0]))

#ifdef CONFIG_SCAN
/** The next mode for the VFO scan: built in, turned on, not T mode */
static uint8_t _ui_scanNextMode(uint8_t mode, bool down)
{
    size_t i = 0;
    while((i < UI_MODE_COUNT) && (uiModes[i] != mode))
        i++;
    for(size_t k = 1; k <= UI_MODE_COUNT; k++)
    {
        uint8_t m = uiModes[(i + (down ? UI_MODE_COUNT - k : k))
                            % UI_MODE_COUNT];
        if((m != OPMODE_TETRA) && _ui_modeOn(m))
            return m;
    }
    return mode;
}
#endif

/**
 * Change to a radio mode, to its own place (_ui_fsm_toModePlace()).
 */
static void _ui_setMode(uint8_t next, bool *sync_rtx,
                        enum vpQueueFlags queueFlags)
{
    #ifdef UI_MEMORY_BY_MODE
    if(_ui_fsm_toModePlace(state.channel.mode, next, sync_rtx))
    {
        vp_announceRadioMode(state.channel.mode, queueFlags);
        return;
    }
    #endif
    state.channel.mode = next;
    *sync_rtx = true;
    vp_announceRadioMode(state.channel.mode, queueFlags);
}

/**
 * Next radio mode: FM, M17, TETRA, DMR, NXDN, P25, D-STAR, YSF, dPMR (the
 * ones built in). Side key + 5,
 * or a long 5 on the main screens.
 */
#ifdef CONFIG_CHLIST
/**
 * Mode change in a zone: the next mode the zone has (and turned on), on its
 * first channel in the zone. The zone is locked: no mode it does not have.
 */
static void _ui_zoneNextMode(size_t i, bool *sync_rtx)
{
    bankHdr_t bank = { 0 };
    cps_readBankHeader(&bank, state.bank);
    for(size_t step = 1; step < UI_MODE_COUNT; step++)
    {
        uint8_t mode = uiModes[(i + step) % UI_MODE_COUNT];
        if(!_ui_modeOn(mode))
            continue;
        for(uint16_t j = 0; j < bank.ch_count; j++)
        {
            channel_t ch;
            int32_t k = cps_readBankData(state.bank, j);
            if((cps_readChannel(&ch, k) != -1) && (ch.mode == mode))
            {
                _ui_fsm_loadChannel((int16_t)j, sync_rtx);
                return;
            }
        }
    }
    _ui_keyNote("No other mode in zone");
}
#endif

static void _ui_cycleMode(bool *sync_rtx, enum vpQueueFlags queueFlags)
{
    size_t i = 0;

    // An unknown mode goes back to the first, so that it is not locked out
    while((i < UI_MODE_COUNT) && (uiModes[i] != state.channel.mode))
        i++;
    #ifdef CONFIG_CHLIST
    // In a zone: only the modes it has
    if((state.ui_screen == MAIN_MEM) && state.bank_enabled)
    {
        _ui_zoneNextMode(i, sync_rtx);
        return;
    }
    #endif
    #ifdef CONFIG_SPECTRUM
    // From the spectrum view (FM only): back to the main screen first, so
    // that memory mode stays memory mode
    if(state.ui_screen == SPECTRUM)
    {
        spectrum_stop();
        state.ui_screen = ui_state.last_main_state;
    }
    #endif
    // The next mode turned on (FM always is)
    size_t next = (i + 1) % UI_MODE_COUNT;
    for(size_t n = 0; (n < UI_MODE_COUNT) && !_ui_modeOn(uiModes[next]); n++)
        next = (next + 1) % UI_MODE_COUNT;
    if(uiModes[next] != state.channel.mode)
        _ui_setMode(uiModes[next], sync_rtx, queueFlags);
}

/**
 * The mode in use turned off (Settings > Radio, or the settings it started
 * with): on to the next mode turned on.
 */
static void _ui_leaveModeOff(bool *sync_rtx)
{
    if(_ui_modeOn(state.channel.mode))
        return;
    #ifdef CONFIG_SCAN
    if(ui_state.scan_on)
        _ui_scanStop();
    #endif
    // Turned off in a menu: change as the main screen under it would, so
    // that memory mode stays memory mode
    uint8_t screen = state.ui_screen;
    bool onMain = (screen == MAIN_VFO) || (screen == MAIN_MEM);
    if(!onMain)
        state.ui_screen = (ui_state.last_main_state == MAIN_MEM) ? MAIN_MEM
                                                                 : MAIN_VFO;
    _ui_cycleMode(sync_rtx, vp_getVoiceLevelQueueFlags());
    #ifdef CONFIG_CHLIST
    if(!_ui_modeOn(state.channel.mode) && state.bank_enabled
       && (state.ui_screen == MAIN_MEM))
    {
        // A zone of that mode alone: out of it
        state.channel_index = cps_readBankData(state.bank,
                                               state.channel_index);
        state.bank_enabled = false;
        _ui_cycleMode(sync_rtx, vp_getVoiceLevelQueueFlags());
    }
    #endif
    if(!onMain)
        state.ui_screen = screen;
}

#ifdef CONFIG_EXTRA_RAM
/**
 * Settings > Extra memory: green, then a number typed to the end. Only that
 * changes the setting; the radio restarts at once.
 */
static void _ui_extraRamKey(kbd_msg_t msg)
{
    char *digits = ui_state.extra_digits;
    size_t n = strlen(digits);

    if(msg.repeat)
        return;
    if(!ui_state.edit_mode)
    {
        if(msg.keys & KEY_ESC)
            _ui_menuBack(MENU_SETTINGS);
        else if((msg.keys & KEY_ENTER)
                && (platform_extraRamBlock() == EXTRA_RAM_FREE))
        {
            digits[0] = '\0';
            ui_state.extra_failed = false;
            ui_state.edit_mode = true;
        }
        return;
    }
    if(msg.keys & KEY_ESC)
        ui_state.edit_mode = false;
    else if(input_isNumberPressed(msg) && (n < sizeof(ui_state.extra_digits) - 1))
    {
        digits[n] = (char)('0' + input_getPressedNumber(msg));
        digits[n + 1] = '\0';
        if(n + 2 < sizeof(ui_state.extra_digits))
            return;
        ui_state.edit_mode = false;
        if(strcmp(digits, EXTRA_RAM_CODE) != 0)
            return;
        nvm_writeSettings(&state.settings);
        platform_setExtraRam(!platform_extraRam());
        ui_state.extra_failed = true; // Still here: nothing was changed
    }
}
#endif

/* Settings changed from outside the UI (ui_settingsChanged()) */
static volatile bool settingsChanged = false;

void ui_settingsChanged(void)
{
    settingsChanged = true;
    ui_pushEvent(EVENT_STATUS, 0);
}

/**
 * Settings changed from outside: the backlight as they say (dimmed, or off
 * in standby, as it was) and the rtx configured again (squelch, M17).
 */
static void _ui_takeSettingsChange(bool *sync_rtx)
{
    if(!settingsChanged)
        return;
    settingsChanged = false;
    if(!standby)
        display_setBacklightLevel(dimmed ? _ui_dimLevel()
                                         : state.settings.brightness);
#ifdef CONFIG_TETRA
    _ui_tetraApplySettings();
#endif
#ifdef CONFIG_DMR_RX
    _ui_dmrApplySettings();
#endif
#ifdef CONFIG_NXDN_RX
    _ui_nxdnApplySettings();
#endif
#ifdef CONFIG_P25_RX
    _ui_p25ApplySettings();
#endif
#ifdef CONFIG_DPMR
    _ui_dpmrApplySettings();
#endif
    *sync_rtx = true;
}

/* A mode asked for from outside the UI (ui_requestMode()), -1 for none */
static volatile int16_t requestedMode = -1;

bool ui_requestMode(uint8_t mode)
{
    size_t i = 0;
    while((i < UI_MODE_COUNT) && (uiModes[i] != mode))
        i++;
    if(i == UI_MODE_COUNT)
        return false;

    requestedMode = mode;
    ui_pushEvent(EVENT_STATUS, 0);
    return true;
}

uint8_t ui_modesBuiltIn(uint8_t *modes, uint8_t max)
{
    uint8_t n = 0;
    for(size_t i = 0; (i < UI_MODE_COUNT) && (n < max); i++)
        modes[n++] = uiModes[i];
    return n;
}

static void _ui_chEntryCancel(void);

/**
 * The mode asked for with ui_requestMode(), as a long 5 would change it,
 * from the main screen. Not while transmitting: the request is dropped.
 */
static void _ui_leaveBorrowed(bool *sync_rtx);

static void _ui_takeModeRequest(bool txOngoing, bool *sync_rtx)
{
    int16_t mode = requestedMode;
    if(mode < 0)
        return;
    requestedMode = -1;
    if(txOngoing || (rtx_getCurrentStatus().opStatus == TX))
        return;
    _ui_leaveBorrowed(sync_rtx);
    if((state.ui_screen != MAIN_VFO) && (state.ui_screen != MAIN_MEM))
    {
        state.ui_screen = (ui_state.last_main_state == MAIN_MEM) ? MAIN_MEM
                                                                 : MAIN_VFO;
        ui_state.edit_mode = false;
        macro_menu = false;
    }
    _ui_chEntryCancel();
    #ifdef CONFIG_SCAN
    _ui_scanStop();
    #endif
    if(state.channel.mode != (uint8_t)mode)
        _ui_setMode((uint8_t)mode, sync_rtx, vp_getVoiceLevelQueueFlags());
}

/**
 * @return true for a long press of 5 on its own, which changes the mode.
 */
static bool _ui_isModeKey(kbd_msg_t msg)
{
    return msg.long_press && (msg.keys == KEY_5);
}

/* Typing a memory channel number: jump after this long without a key */
#define CH_ENTRY_TIMEOUT_MS 2000
/* Digits of a memory channel number */
#define CH_ENTRY_MAX_DIGITS 4

/*
 * Number key pressed in memory mode: typed when released, so that holding
 * it for its function does not type it first.
 */
static keyboard_t memPendingKey;

static void _ui_chEntryCancel(void)
{
    ui_state.ch_entry = 0;
    ui_state.ch_entry_digits = 0;
}

/**
 * Jump to the memory channel typed, if there is one with that number.
 */
static void _ui_chEntryConfirm(bool *sync_rtx)
{
    uint16_t number = ui_state.ch_entry;

    _ui_chEntryCancel();
    if(number == 0)
        return;

#ifdef CONFIG_SIDES
    if(state.dwSide != 0 && _ui_dwActive())
    {
        const struct zoneKept kept =
            _ui_zoneLook(state.settings.sideZone[state.dwSide - 1]);
        const int32_t at =
            _ui_zoneToList(_ui_indexOfNumber(number, OPMODE_FM));
        _ui_zoneBack(kept);
        if(at >= 0)
            state.settings.sideChannel[state.dwSide - 1] = (uint16_t)(at + 1);
        return;
    }
#endif
    // The number among the channels of the mode in use, as shown
    int32_t idx = _ui_indexOfNumber(number, state.channel.mode);
    if(idx < 0)
        return;
    if((_ui_fsm_loadChannel((int16_t)idx, sync_rtx) != -1)
       && (state.channel_index == idx))
    {
        vp_announceChannelName(&state.channel, state.channel_number,
                               vp_getVoiceLevelQueueFlags());
    }
}

static void _ui_chEntryDigit(uint8_t digit, bool *sync_rtx)
{
    // No channel 0
    if((ui_state.ch_entry_digits == 0) && (digit == 0))
        return;

    ui_state.ch_entry = ui_state.ch_entry * 10 + digit;
    ui_state.ch_entry_digits++;
    ui_state.ch_entry_tick = getTick();
    vp_flush();
    vp_queueInteger(digit);
    vp_play();

    if(ui_state.ch_entry_digits >= CH_ENTRY_MAX_DIGITS)
        _ui_chEntryConfirm(sync_rtx);
}

static void _ui_fsm_menuMacro(kbd_msg_t msg, bool *sync_rtx);

/**
 * Number keys in memory mode:
 * - short press, on release: type a channel number; Enter jumps to it, ESC
 *   cancels, and it jumps on its own after CH_ENTRY_TIMEOUT_MS;
 * - long press: the function of side key + that number.
 * In T mode 0 on its own stays the recent calls key, see _ui_tetraKeys().
 *
 * @return true if the key was used.
 */
static bool _ui_memNumberKeys(kbd_msg_t msg, bool *sync_rtx)
{
    bool typing = ui_state.ch_entry_digits > 0;

    // Released before its long press: type it
    if((memPendingKey != 0) && ((msg.keys & memPendingKey) == 0))
    {
#ifdef UI_CALL_HISTORY
        // 0 first, no channel number: the call history
        if((memPendingKey == KEY_0) && !typing)
        {
            memPendingKey = 0;
            _ui_historyOpen();
            return true;
        }
#endif
        _ui_chEntryDigit(__builtin_ctz(memPendingKey), sync_rtx);
        memPendingKey = 0;
        typing = ui_state.ch_entry_digits > 0;
        if(msg.keys == 0)
            return true;
    }

    keyboard_t number = msg.keys & KBD_NUM_MASK;
    bool oneNumber = (number != 0) && (msg.keys == number)
                  && ((number & (number - 1)) == 0);

    if(!oneNumber)
    {
        if(typing && (msg.keys & KEY_ENTER))
        {
            _ui_chEntryConfirm(sync_rtx);
            return true;
        }
        if(typing && (msg.keys & KEY_ESC))
        {
            _ui_chEntryCancel();
            return true;
        }
        // Any other key gives up the number and does its own thing
        if(msg.keys != 0)
            _ui_chEntryCancel();
        return false;
    }

    uint8_t digit = input_getPressedNumber(msg);

    #ifdef CONFIG_TETRA
    if((digit == 0) && !typing && (state.channel.mode == OPMODE_TETRA))
        return false;
    #endif
    #ifdef CONFIG_SCAN
    // Long 0: scan (FM, M17, DMR, NXDN); once a number is started, still a
    // digit
    if((digit == 0) && !typing && msg.long_press
       && (state.channel.mode != OPMODE_TETRA))
    {
        memPendingKey = 0;
        if(!_ui_trunkSearch())
            _ui_scanStart(sync_rtx);
        return true;
    }
    #endif
    if(msg.long_press)
    {
        memPendingKey = 0;
        if(digit == 0)
        {
            _ui_chEntryDigit(0, sync_rtx);
            return true;
        }
        _ui_chEntryCancel();
        _ui_fsm_menuMacro(msg, sync_rtx);
        return true;
    }

    memPendingKey = number;
    return true;
}

#ifdef CONFIG_UI_FM_SCREEN
/* VFO screen: a number pressed, typed when let go before its long press */
static keyboard_t vfoPendingKey;

/** Start typing a frequency in the VFO, with its first digit */
static void _ui_vfoStartInput(uint8_t digit)
{
#ifdef CONFIG_SIDES
    ui_state.last_main_state = state.ui_screen;
#endif
    state.ui_screen = MAIN_VFO_INPUT;
    ui_state.input_position = 1;
    ui_state.input_set = SET_RX;
    vp_announceInputReceiveOrTransmit(false, vpqInit);
    vp_queueInteger(digit);
    vp_play();
    ui_state.new_tx_frequency = 0;
    ui_state.input_number = digit;
    ui_state.new_rx_frequency = _ui_freq_add_digit(0, ui_state.input_position,
                                                   digit);
}

/**
 * Number keys on the VFO screen: a short press starts typing a frequency
 * when let go; a long one does its shortcut (long 0: scan) and types
 * nothing, so holding 5 to change mode does not show a frequency typed.
 *
 * @return true if the key was used.
 */
static bool _ui_vfoNumberKeys(kbd_msg_t msg, bool *sync_rtx)
{
    if((vfoPendingKey != 0) && ((msg.keys & vfoPendingKey) == 0))
    {
        uint8_t digit = (uint8_t)__builtin_ctz(vfoPendingKey);
        vfoPendingKey = 0;
#ifdef UI_CALL_HISTORY
        // 0 does not start a frequency: the call history
        if(digit == 0)
        {
            _ui_historyOpen();
            return true;
        }
#endif
        _ui_vfoStartInput(digit);
        if(msg.keys == 0)
            return true;
    }

    keyboard_t number = msg.keys & KBD_NUM_MASK;
    bool oneNumber = (number != 0) && (msg.keys == number)
                  && ((number & (number - 1)) == 0);
    if(!oneNumber)
    {
        if(msg.keys != 0)
            vfoPendingKey = 0;
        return false;
    }

    uint8_t digit = input_getPressedNumber(msg);
    #ifdef CONFIG_TETRA
    // In T mode 0 is the recent calls key (_ui_tetraKeys())
    if((digit == 0) && (state.channel.mode == OPMODE_TETRA))
        return false;
    #endif

    if(msg.long_press)
    {
        vfoPendingKey = 0;
        #ifdef CONFIG_SCAN
        if((digit == 0) && _ui_trunkSearch())
            return true;
        if(digit == 0)
        {
            // Any mode's VFO (T mode returned above)
            _ui_scanStart(sync_rtx);
            return true;
        }
        #endif
        _ui_fsm_menuMacro(msg, sync_rtx);
        return true;
    }

    vfoPendingKey = number;
    return true;
}
#endif

static void _ui_fsm_menuMacro(kbd_msg_t msg, bool *sync_rtx)
{
    // Red with the menu latched open (side key held long): close it
    if(macro_latched && (msg.keys == KEY_ESC) && !msg.long_press)
    {
        macro_latched = false;
        macro_menu = false;
        return;
    }
    // If there is no keyboard left and right select the menu entry to edit
#if defined(CONFIG_UI_NO_KEYBOARD)
    if (msg.keys & KNOB_LEFT)
    {
        ui_state.macro_menu_selected--;
        ui_state.macro_menu_selected += 9;
        ui_state.macro_menu_selected %= 9;
    }
    if (msg.keys & KNOB_RIGHT)
    {
        ui_state.macro_menu_selected++;
        ui_state.macro_menu_selected %= 9;
    }
    if ((msg.keys & KEY_ENTER) && !msg.long_press)
        ui_state.input_number = ui_state.macro_menu_selected + 1;
    else
        ui_state.input_number = 0;
#else // CONFIG_UI_NO_KEYBOARD
    ui_state.input_number = input_getPressedNumber(msg);
#endif // CONFIG_UI_NO_KEYBOARD
    // CTCSS Encode/Decode Selection
    enum vpQueueFlags queueFlags = vp_getVoiceLevelQueueFlags();

    switch(ui_state.input_number)
    {
        case 1:
            if(state.channel.mode == OPMODE_FM)
            {
                _ui_handleToneSelectScroll(true);
                *sync_rtx                 = true;
                vp_announceCTCSS(
                    state.channel.fm.rxToneEn, state.channel.fm.rxTone,
                    state.channel.fm.txToneEn, state.channel.fm.txTone,
                    queueFlags | vpqIncludeDescriptions);
            }
#ifdef CONFIG_DMR_RX
            // DMR: the colour code received, any or one: the one heard
            // last, else the one sent
            else if(state.channel.mode == OPMODE_DMR)
            {
                if(state.settings.dmrColourCode != 0)
                {
                    state.settings.dmrColourCode = 0;
                }
                else
                {
                    struct dmrStatus ds;
                    dmr_getStatus(&ds);
                    uint8_t c = 1;
                    #ifdef CONFIG_DMR_TX
                    c = dmrTx_colourCode(state.settings.dmrTxCc);
                    #endif
                    if(ds.ccKnown)
                        c = ds.colourCode;
                    state.settings.dmrColourCode = (uint8_t)(c + 1);
                }
                _ui_dmrApplySettings();
            }
#endif
#ifdef CONFIG_DPMR
            else if(state.channel.mode == OPMODE_DPMR)
                _ui_dpmrToggleCode();
#endif
            break;
        case 2:
            if (state.channel.mode == OPMODE_FM)
            {
                if (state.channel.fm.txTone == 0)
                {
                    state.channel.fm.txTone = CTCSS_FREQ_NUM-1;
                }
                else
                {
                    state.channel.fm.txTone--;
                }

                state.channel.fm.txTone %= CTCSS_FREQ_NUM;
                state.channel.fm.rxTone = state.channel.fm.txTone;
                *sync_rtx = true;
                vp_announceCTCSS(state.channel.fm.rxToneEn,
                                 state.channel.fm.rxTone,
                                 state.channel.fm.txToneEn,
                                 state.channel.fm.txTone,
                                 queueFlags);
            }
#ifdef CONFIG_DMR_TX
            // DMR: the colour code sent, down
            else if(state.channel.mode == OPMODE_DMR)
                _ui_changeDmrSetting(DMR_TX_CC, -1);
#endif
            break;

        case 3:
            if(state.channel.mode == OPMODE_FM)
            {
                state.channel.fm.txTone++;
                state.channel.fm.txTone %= CTCSS_FREQ_NUM;
                state.channel.fm.rxTone = state.channel.fm.txTone;
                *sync_rtx = true;
                vp_announceCTCSS(state.channel.fm.rxToneEn,
                                 state.channel.fm.rxTone,
                                 state.channel.fm.txToneEn,
                                 state.channel.fm.txTone,
                                 queueFlags |vpqIncludeDescriptions);
            }
#ifdef CONFIG_DMR_TX
            // DMR: the colour code sent, up
            else if(state.channel.mode == OPMODE_DMR)
                _ui_changeDmrSetting(DMR_TX_CC, 1);
#endif
            break;
        case 4:
            if(state.channel.mode == OPMODE_FM)
            {
                _ui_fmWidthNext(&state.channel);
                *sync_rtx = true;
                if (!state.channel.am)
                    vp_announceBandwidth(state.channel.bandwidth, queueFlags);
            }
#ifdef CONFIG_DMR_RX
            // DMR: the timeslot shown (both, then TS1, TS2), as #
            else if(state.channel.mode == OPMODE_DMR)
                _ui_changeDmrSetting(DMR_TIMESLOT, 1);
#endif
            break;
        case 5:
            _ui_cycleMode(sync_rtx, queueFlags);
            break;
        case 6:

            switch(state.channel.power)
            {
                case 1000:
                    state.channel.power = 2500;
                    break;

                case 2500:
                    state.channel.power = 5000;
                    break;

                default:
                    state.channel.power = 1000;
            }

            *sync_rtx = true;
            vp_announcePower(state.channel.power, queueFlags);
            break;
#ifdef CONFIG_SCREEN_BRIGHTNESS
        case 7:
            _ui_changeBrightness(-5);
            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                   state.settings.brightness);
            break;
        case 8:
            _ui_changeBrightness(+5);
            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                   state.settings.brightness);
            break;
#endif
        case 9:
            if (!ui_state.input_locked)
                ui_state.input_locked = true;
            else
                ui_state.input_locked = false;
            break;
    }

#ifdef CONFIG_SPECTRUM
    // Side key + 0 in FM: the spectrum view
    bool mainScreen = (state.ui_screen == MAIN_VFO)
                   || (state.ui_screen == MAIN_MEM);
    if((msg.keys & KEY_0) && !msg.long_press && mainScreen
       && (state.channel.mode == OPMODE_FM))
    {
        macro_latched = false;
        macro_menu = false;
        _ui_spectrumOpen();
        return;
    }
#endif
#ifdef CONFIG_TETRA_LOG
    // Side key + 0: send the stored TETRA log over the cable
    if((msg.keys & KEY_0) && !msg.long_press)
        tetraLog_requestHistory();
#endif

#if defined(PLATFORM_TTWRPLUS)
    if(msg.keys & KEY_VOLDOWN)
#else
    if(msg.keys & KEY_LEFT || msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
#endif // PLATFORM_TTWRPLUS
    {
#ifdef CONFIG_KNOB_ABSOLUTE // If the radio has an absolute position knob
        state.settings.sqlLevel = platform_getChSelector() - 1;
#endif // CONFIG_KNOB_ABSOLUTE
        if(state.settings.sqlLevel > 0)
        {
            state.settings.sqlLevel -= 1;
            *sync_rtx = true;
            vp_announceSquelch(state.settings.sqlLevel, queueFlags);
        }
    }

#if defined(PLATFORM_TTWRPLUS)
    else if(msg.keys & KEY_VOLUP)
#else
    else if(msg.keys & KEY_RIGHT || msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
#endif // PLATFORM_TTWRPLUS
    {
#ifdef CONFIG_KNOB_ABSOLUTE
        state.settings.sqlLevel = platform_getChSelector() - 1;
#endif
        if(state.settings.sqlLevel < 15)
        {
            state.settings.sqlLevel += 1;
            *sync_rtx = true;
            vp_announceSquelch(state.settings.sqlLevel, queueFlags);
        }
    }
}

static void _ui_menuUp(uint8_t menu_entries)
{
    if(ui_state.menu_selected > 0)
        ui_state.menu_selected -= 1;
    else
        ui_state.menu_selected = menu_entries - 1;
    vp_playMenuBeepIfNeeded(ui_state.menu_selected==0);
}

static void _ui_menuDown(uint8_t menu_entries)
{
    if(ui_state.menu_selected < menu_entries - 1)
        ui_state.menu_selected += 1;
    else
        ui_state.menu_selected = 0;
    vp_playMenuBeepIfNeeded(ui_state.menu_selected==0);
}

/* Last selection on each screen, for going back to the item left from */
#if defined(CONFIG_VOX) && defined(CONFIG_MIC_TEST)
/* Mic test: the microphone is kept captured while its page is shown */
static bool micTestOn;
#endif
static uint8_t menuSelOfScreen[SETTINGS_KEYMAP + 1];
/* The same for each settings group (they share SETTINGS_RADIO) */
static uint8_t menuSelOfGroup[RG_COUNT];

/* Menus and settings pages open on the item they were left on */
static bool _ui_remembersPlace(uint8_t screen)
{
    switch(screen)
    {
        case MENU_TOP: case MENU_SETTINGS: case MENU_INFO: case MENU_PROGRAM:
        case MENU_TOOLS:
        case SETTINGS_DISPLAY: case SETTINGS_RADIO: case SETTINGS_M17:
        case SETTINGS_FM: case SETTINGS_TETRA: case SETTINGS_DMR:
        case SETTINGS_NXDN: case SETTINGS_P25: case SETTINGS_DPMR:
        case SETTINGS_MEMORY:
            return true;
        default:
            return false;
    }
}

static void _ui_menuBack(uint8_t prev_state)
{
    if(ui_state.edit_mode)
    {
        ui_state.edit_mode = false;
    }
    else
    {
#ifdef CONFIG_NVM_SAVE_ON_CHANGE
        // Leaving the settings: save them soon (core/state.h)
        if((prev_state == MENU_SETTINGS)
           || ((state.ui_screen == MENU_SETTINGS) && (prev_state == MENU_TOP)))
            state_requestQuickSave();
#endif
        // Return to previous menu
        state.ui_screen = prev_state;
        // On the item it was left from; the main screens start over
        ui_state.menu_selected = 0;
        if((prev_state <= SETTINGS_KEYMAP) && (prev_state != MAIN_VFO)
           && (prev_state != MAIN_MEM))
            ui_state.menu_selected = menuSelOfScreen[prev_state];
        vp_playMenuBeepIfNeeded(true);
    }
}

static void _ui_textInputReset(char *buf, size_t bufSize)
{
    ui_state.input_number = 0;
    ui_state.input_position = 0;
    ui_state.input_set = 0;
    ui_state.last_keypress = 0;
    memset(buf, 0, bufSize);
    buf[0] = '_';
}

static void _ui_textInputKeypad(char *buf, uint8_t max_len, kbd_msg_t msg,
                         bool callsign)
{
    long long now = getTick();
    // Get currently pressed number key
    uint8_t num_key = input_getPressedChar(msg);

    bool key_timeout = ((now - ui_state.last_keypress) >= input_longPressTimeout);
    bool same_key = ui_state.input_number == num_key;
    // Get number of symbols related to currently pressed key
    uint8_t num_symbols = 0;
    if(callsign)
    {
        num_symbols = strlen(symbols_ITU_T_E161_callsign[num_key]);
        if(num_symbols == 0)
            return;
    }
#ifdef CONFIG_CHLIST_EDIT
    else if(textHexMode)
    {
        // A key typed in hexadecimal (Menu > Channel list)
        num_symbols = strlen(hexSyms[num_key]);
        if(num_symbols == 0)
            return;
    }
#endif
    else
        num_symbols = strlen(symbols_ITU_T_E161[num_key]);

    // Return if max length is reached or finished editing last character
    if((ui_state.input_position >= max_len) || ((ui_state.input_position == (max_len-1)) && (key_timeout || !same_key)))
        return;

    // Skip keypad logic for first keypress
    if(ui_state.last_keypress != 0)
    {
        // Same key pressed and timeout not expired: cycle over chars of current key
        if(same_key && !key_timeout)
        {
            ui_state.input_set = (ui_state.input_set + 1) % num_symbols;
        }
        // Different key pressed: save current char and change key
        else
        {
            ui_state.input_position += 1;
            ui_state.input_set = 0;
        }
    }
    // Show current character on buffer
    if(callsign)
        buf[ui_state.input_position] = symbols_ITU_T_E161_callsign[num_key][ui_state.input_set];
#ifdef CONFIG_CHLIST_EDIT
    else if(textHexMode)
        buf[ui_state.input_position] = hexSyms[num_key][ui_state.input_set];
#endif
    else
    {
        buf[ui_state.input_position] = symbols_ITU_T_E161[num_key][ui_state.input_set];
    }
    // Announce the character
    vp_announceInputChar(buf[ui_state.input_position]);
    // Update reference values
    ui_state.input_number = num_key;
    ui_state.last_keypress = now;
}

static void _ui_textInputConfirm(char *buf)
{
    // Nothing typed: only the cursor
    if((ui_state.input_position == 0) && (buf[0] == '_'))
    {
        buf[0] = '\0';
        return;
    }
    buf[ui_state.input_position + 1] = '\0';
}

static void _ui_textInputDel(char *buf)
{
    // announce the char about to be backspaced.
    // Note this assumes editing callsign.
    // If we edit a different buffer which allows the underline char, we may
    // not want to exclude it, but when editing callsign, we do not want to say
    // underline since it means the field is empty.
    if(buf[ui_state.input_position]
    && buf[ui_state.input_position]!='_')
        vp_announceInputChar(buf[ui_state.input_position]);

    buf[ui_state.input_position] = '\0';
    // Move back input cursor
    if(ui_state.input_position > 0)
    {
        ui_state.input_position--;
    // If we deleted the initial character, reset starting condition
    }
    else
        ui_state.last_keypress = 0;
    ui_state.input_set = 0;
}

static void _ui_numberInputKeypad(uint32_t *num, kbd_msg_t msg)
{
    long long now = getTick();

#ifdef CONFIG_UI_NO_KEYBOARD
    // If knob is turned, increment or Decrement
    if (msg.keys & KNOB_LEFT)
    {
        *num = *num + 1;
        if (*num % 10 == 0)
            *num = *num - 10;
    }

    if (msg.keys & KNOB_RIGHT)
    {
        if (*num == 0)
            *num = 9;
        else
        {
            *num = *num - 1;
            if (*num % 10 == 9)
                *num = *num + 10;
        }
    }

    // If enter is pressed, advance to the next digit
    if (msg.keys & KEY_ENTER)
    {
        uint32_t tmp = 0;
        if (!__builtin_mul_overflow(*num, 10, &tmp))
            *num = tmp;
    }

    // Announce the character
    vp_announceInputChar('0' + *num % 10);

    // Update reference values
    ui_state.input_number = *num % 10;
#else
    // Get currently pressed number key
    uint8_t num_key = input_getPressedNumber(msg);

    uint32_t tmp = 0;

    // Add a another digit onto the offset only if
    // it won't cause an overflow
    if (__builtin_mul_overflow(*num, 10, &tmp) ||
        __builtin_add_overflow(tmp, num_key, &tmp))
        return;

    *num = tmp;

    // Announce the character
    vp_announceInputChar('0' + num_key);

    // Update reference values
    ui_state.input_number = num_key;
#endif

    ui_state.last_keypress = now;
}

static void _ui_numberInputDel(uint32_t *num)
{
    // announce the digit about to be backspaced.
    vp_announceInputChar('0' + *num % 10);

    // Move back input cursor
    if(ui_state.input_position > 0)
        ui_state.input_position--;
    else
        ui_state.last_keypress = 0;

    ui_state.input_set = 0;
}

#ifdef CONFIG_SIDES
/** B and C on saved channels, which moved if the channel list is another. One
 * on a channel of the old list goes to its frequency */
static void _ui_sidesOfList(void)
{
    const uint16_t now = (uint16_t)chlist_channelCount();
    const uint16_t was = state.settings.listChannels;
    if (now == was)
        return;
    for (int i = 0; i < 2; i++) {
        const uint16_t at = state.settings.sideChannel[i];
        state.settings.sideChannel[i] =
            (at > was) ? (uint16_t)(at - was + now) : 0;
        if (state.settings.sideZone[i] > memzone_count())
            state.settings.sideZone[i] = 0;
    }
    state.settings.listChannels = now;
}
#endif

#ifdef CONFIG_VOX_TAP
bool ui_voxAllowed(void)
{
    return (state.ui_screen == MAIN_MEM || state.ui_screen == MAIN_VFO)
        && !ui_state.scan_on && !macro_menu;
}
#endif

void ui_init()
{
    last_event_tick = getTick();
    redraw_needed = true;
    _ui_calculateLayout(&layout);
    layout_ready = true;
    // Initialize struct ui_state to all zeroes
    // This syntax is called compound literal
    // https://stackoverflow.com/questions/6891720/initialize-reset-struct-to-zero-null
    ui_state = (const struct ui_state_t){ 0 };

#ifdef CONFIG_TETRA
    // TETRA settings, and the talkgroup filter of the last power off
    _ui_tetraApplySettings();
    if (!state.settings.tetraFilterReset
        && state.settings.tetraFilter < tetraIds_filterCount()) {
        tetraIds_selectFilter(state.settings.tetraFilter);
    }
#endif
#ifdef CONFIG_SIDES
    _ui_sidesOfList();
#endif
#ifdef UI_MEMORY_BY_MODE
    _ui_checkStartChannel();
#endif
#ifdef CONFIG_DMR_RX
    _ui_dmrApplySettings();
#endif
#ifdef CONFIG_NXDN_RX
    _ui_nxdnApplySettings();
#endif
#ifdef CONFIG_P25_RX
    _ui_p25ApplySettings();
#endif
#ifdef CONFIG_DPMR
    _ui_dpmrApplySettings();
#endif

    // Turned off on a memory channel: start on it again, the VFO kept
    state.vfo_channel = state.channel;
    if(state.settings.memChannel != 0)
    {
        bool sync = false;
        if(_ui_fsm_loadChannel((int16_t)(state.settings.memChannel - 1),
                               &sync) != -1)
        {
            state.ui_screen = MAIN_MEM;
            ui_state.last_main_state = MAIN_MEM;
        }
        else
        {
            // Not in the channel list any more
            state.settings.memChannel = 0;
        }
    }

#ifdef CONFIG_EXTRA_RAM
    /*
     * Once, at the first start without the extra memory: open its page at the
     * warning. Only the number typed there changes anything. Noted as asked
     * at once, so that a start never asks again; not with a low battery,
     * which is asked later.
     */
    if(!state.settings.extraRamAsked && !platform_extraRam()
       && (platform_extraRamBlock() == EXTRA_RAM_FREE))
    {
        state.settings.extraRamAsked = 1;
        nvm_writeSettings(&state.settings);
        state.ui_screen = SETTINGS_EXTRA_RAM;
        ui_state.edit_mode = true;
    }
#endif
}


#ifdef CONFIG_BOOT_SPLASH_MAP
#ifdef CONFIG_UI_TALL
#include "ui/boot_splash_tall.h"
#else
#include "ui/boot_splash.h"
#endif

bool ui_splashStep(void)
{
    bootSplash_step();
    return false; /* Never stops the startup sound it runs beside */
}

void ui_splashFinish(void)
{
    while (!bootSplash_step())
        sleepFor(0u, 5u);
    sleepFor(0u, SPLASH_HOLD_MS);
}
#elif __has_include("splash_image.h")
#include "splash_image.h"
#define LOCAL_SPLASH
#endif

void ui_drawSplashScreen()
{
#ifdef CONFIG_BOOT_SPLASH_MAP
#ifdef GIT_VERSION
    bootSplash_draw(GIT_VERSION);
#else
    bootSplash_draw("");
#endif
    vp_announceSplashScreen();
    return;
#endif
#ifdef LOCAL_SPLASH
    _ui_drawSplashImage();
    vp_announceSplashScreen();
    return;
#endif
    #ifdef CONFIG_UI_STATUS_BAR
    _ui_drawSplash();
    vp_announceSplashScreen();
    return;
    #endif
    gfx_clearScreen();

    #if CONFIG_SCREEN_HEIGHT > 64
    static const point_t    logo_orig = {0, (CONFIG_SCREEN_HEIGHT / 2) - 6};
    static const point_t    call_orig = {0, CONFIG_SCREEN_HEIGHT - 8};
    static const fontSize_t logo_font = FONT_SIZE_12PT;
    static const fontSize_t call_font = FONT_SIZE_8PT;
    #else
    static const point_t    logo_orig = {0, 19};
    static const point_t    call_orig = {0, CONFIG_SCREEN_HEIGHT - 8};
    static const fontSize_t logo_font = FONT_SIZE_8PT;
    static const fontSize_t call_font = FONT_SIZE_6PT;
    #endif

    #ifdef CONFIG_SPLASH_LOGO
    // A radio's own start screen (hwconfig.h)
    gfx_print(logo_orig, logo_font, TEXT_ALIGN_CENTER, yellow_fab413, CONFIG_SPLASH_LOGO);
    gfx_print(call_orig, call_font, TEXT_ALIGN_CENTER, color_white, CONFIG_SPLASH_LINE);
    #else
    gfx_print(logo_orig, logo_font, TEXT_ALIGN_CENTER, yellow_fab413, "O P N\nR T X");
    gfx_print(call_orig, call_font, TEXT_ALIGN_CENTER, color_white, state.settings.callsign);
    #endif

    vp_announceSplashScreen();
}

/**
 * The memory channel in use, kept with the settings, so that the radio
 * starts on it again (ui_init()); 0 in VFO mode. Only on the main screens:
 * a menu keeps what was there.
 */
static void _ui_rememberMemory(void)
{
    uint16_t want;
    if(state.ui_screen == MAIN_MEM)
        // Its place in the list: in a zone channel_index is one in the zone
        want = (uint16_t)((state.bank_enabled
                           ? cps_readBankData(state.bank, state.channel_index)
                           : state.channel_index) + 1);
    else if(state.ui_screen == MAIN_VFO)
        want = 0;
    else
        return;
    if(state.settings.memChannel != want)
        state.settings.memChannel = want;
}

void ui_saveState()
{
    _ui_rememberMemory();
    last_state = state;
#ifdef CONFIG_UI_STATUS_BAR
    // A channel in memory mode, in a menu opened from it too
    bool channel = (state.ui_screen == MAIN_MEM)
                || ((state.ui_screen != MAIN_VFO)
                    && (ui_state.last_main_state == MAIN_MEM));
    const bool watch = (state.watchHz != 0);
    const char *name = watch ? "" : channel ? state.channel.name : "";
#ifdef CONFIG_SIDES
    if (watch && state.sideTuned != 0
        && state.settings.sideChannel[state.sideTuned - 1] != 0)
        name = ui_sides.ch[state.sideTuned - 1].name;
    const uint8_t also = state.sideSecond;
    const channel_t *ch = (also == 0 || also == SIDE_NONE)
                            ? &state.channel : &ui_sides.ch[also - 1];
    rssi_t rssi;
    const bool open = rtx_secondOpen(&rssi);
    heard_update(1, open && also != SIDE_NONE, ch->rx_frequency,
                 (also == 0 && !channel) ? "" : ch->name, rssi, getTick());
#endif
    heard_update(0, rtx_rxSquelchOpen()
#ifdef CONFIG_FOX_HUNT
                        /* Not by its offset frequencies */
                        && state.ui_screen != FOX_HUNT
#endif
                 ,
                 watch ? state.watchHz : state.channel.rx_frequency, name,
                 state.rssi, getTick());
#endif
}

#ifdef CONFIG_GPS
static uint16_t priorGPSSpeed = 0;
static int16_t  priorGPSAltitude = 0;
static int16_t  priorGPSDirection = 500; // impossible value init.
static uint8_t  priorGPSFixQuality= 0;
static uint8_t  priorGPSFixType = 0;
static uint8_t  priorSatellitesInView = 0;
static uint32_t vpGPSLastUpdate = 0;

static enum vpGPSInfoFlags GetGPSDirectionOrSpeedChanged()
{
    if (!state.settings.gps_enabled)
        return vpGPSNone;

    uint32_t now = getTick();
    if (now - vpGPSLastUpdate < 8000)
        return vpGPSNone;

    enum vpGPSInfoFlags whatChanged = vpGPSNone;

    if (state.gps_data.fix_quality != priorGPSFixQuality)
    {
        whatChanged |= vpGPSFixQuality;
        priorGPSFixQuality= state.gps_data.fix_quality;
    }

    if (state.gps_data.fix_type != priorGPSFixType)
    {
        whatChanged |= vpGPSFixType;
        priorGPSFixType = state.gps_data.fix_type;
    }

    if (state.gps_data.speed != priorGPSSpeed)
    {
        whatChanged |= vpGPSSpeed;
        priorGPSSpeed = state.gps_data.speed;
    }

    if (state.gps_data.altitude != priorGPSAltitude)
    {
        whatChanged |= vpGPSAltitude;
        priorGPSAltitude = state.gps_data.altitude;
    }

    if (state.gps_data.tmg_true != priorGPSDirection)
    {
        whatChanged |= vpGPSDirection;
        priorGPSDirection = state.gps_data.tmg_true;
    }

    if (state.gps_data.satellites_in_view != priorSatellitesInView)
    {
        whatChanged |= vpGPSSatCount;
        priorSatellitesInView = state.gps_data.satellites_in_view;
    }

    if (whatChanged)
        vpGPSLastUpdate=now;

    return whatChanged;
}
#endif // CONFIG_GPS

#ifdef CONFIG_KEY_REPEAT
/**
 * The screens where up and down kept pressed repeat: menus and lists.
 */
static bool _ui_repeatScreen()
{
    switch (state.ui_screen)
    {
        case MENU_TOP:
        case MENU_BANK:
        case MENU_CHANNEL:
        case MENU_CONTACTS:
        case MENU_SETTINGS:
        case MENU_BACKUP_RESTORE:
        case MENU_PROGRAM:
        case MENU_TOOLS:
        case MENU_INFO:
#ifdef CONFIG_FOX_HUNT
        case FOX_HUNT:
#endif
#ifdef CONFIG_NEARBY
        case NEARBY:
#endif
#ifdef CONFIG_SATELLITES
        case SATELLITES:
#endif
        case SETTINGS_TIMEDATE:
        case SETTINGS_DISPLAY:
        case SETTINGS_GPS:
        case SETTINGS_RADIO:
        case SETTINGS_REPEATER:
        case SETTINGS_KEYMAP:
        case SETTINGS_M17:
        case SETTINGS_FM:
        case SETTINGS_ACCESSIBILITY:
        case SETTINGS_TETRA:
        case SETTINGS_MEMORY:
#ifdef CONFIG_MEMZONE
        case SETTINGS_ZONES:
#endif
        case SETTINGS_CHLIST:
        case SCAN_FOUND:
        case TONE_PICK:
        case TETRA_RECENT:
        case TETRA_FIELD_TEST:
        case TETRA_FINDER:
        case TETRA_HISTORY_VIEW:
        case TETRA_MESSAGES:
        case TETRA_ACTIVITY:
#ifdef CONFIG_DMR_RX
        case DMR_RECENT:
        case SETTINGS_DMR:
#endif
#ifdef UI_CALL_HISTORY
        case CALLS_MENU:
#endif
            return true;
        default:
            return false;
    }
}
#endif

/* A number typed on a menu item that holds one (_ui_menuNumberKey) */
#define NUM_ENTRY_TIMEOUT_MS 2000
static uint32_t num_entry_value;
static long long num_entry_tick;
static uint8_t num_entry_screen;
static uint8_t num_entry_item;

/**
 * A screen timer from a number typed: the seconds shown (5 to 30), else
 * minutes (1 to 59), else seconds again (60 and up); the nearest timer
 * there is. 0 is off.
 */
static uint8_t _ui_timerFromTyped(uint32_t typed)
{
    if (typed == 0)
        return TIMER_OFF;
    long long ms = (typed < 60 && (typed % 5 != 0 || typed > 30))
                 ? typed * 60000LL : typed * 1000LL;
    uint8_t best = TIMER_5S;
    for (uint8_t t = TIMER_5S; t <= TIMER_1H; t++) {
        long long d = _ui_timerMs(t) - ms, bd = _ui_timerMs(best) - ms;
        if ((d < 0 ? -d : d) < (bd < 0 ? -bd : bd))
            best = t;
    }
    return best;
}

/** Transmit power from watts typed: the nearest level (1, 2.5 or 5 W) */
static uint32_t _ui_powerFromTyped(uint32_t watts)
{
    return (watts <= 1) ? 1000 : (watts <= 3) ? 2500 : 5000;
}

#ifdef CONFIG_VOX
/** VOX hang time from seconds typed: the nearest choice */
static uint8_t _ui_voxDelayFromTyped(uint32_t seconds)
{
    uint8_t best = 0;
    for (uint8_t d = 1; d < VOX_DELAYS; d++) {
        long a = (long)vox_hangMs(d) - (long)seconds * 1000;
        long b = (long)vox_hangMs(best) - (long)seconds * 1000;
        if ((a < 0 ? -a : a) < (b < 0 ? -b : b))
            best = d;
    }
    return best;
}
#endif

#ifdef CONFIG_SCAN
/** A frequency typed in 100 Hz, in Hz; 0 if not in a band */
static uint32_t _ui_typedFreq(uint32_t typed)
{
    uint32_t hz = typed * 100u;
    freq_t lo, hi;
    return _ui_bandOf(hz, &lo, &hi) ? hz : 0;
}
#endif

/**
 * The squelch level from a level typed in dBm, without its minus sign
 * (110 for -110 dBm): the nearest level; 0 is off.
 */
static uint8_t _ui_squelchFromTyped(uint32_t dbm)
{
    if (dbm == 0)
        return 0;
    uint8_t best = 1;
    for (uint8_t l = 2; l <= 15; l++) {
        int a = -127 + l * 66 / 15 + (int)dbm;
        int b = -127 + best * 66 / 15 + (int)dbm;
        if ((a < 0 ? -a : a) < (b < 0 ? -b : b))
            best = l;
    }
    return best;
}

/**
 * The range of the selected menu item, when it is a number that can be typed.
 * A number below the minimum is not applied yet (more digits may follow),
 * except 0 where that is allowed.
 *
 * @param zero: set if 0 is a value of its own (off).
 * @return true if it is one.
 */
static bool _ui_menuNumberRange(uint32_t *min, uint32_t *max, bool *zero)
{
    *min = 0;
    *zero = false;
    switch (state.ui_screen)
    {
        case SETTINGS_DISPLAY:
            switch (ui_state.menu_selected)
            {
#ifdef CONFIG_SCREEN_BRIGHTNESS
                case D_BRIGHTNESS:
                    *min = 5;
                    *max = 100;
                    return true;
#endif
                case D_TIMER:
                case D_DIM_TIMER:
                    *max = 3600;
                    *zero = true;
                    return true;
                case D_DIM_LEVEL:
                    *min = DIM_LEVEL_MIN;
                    *max = DIM_LEVEL_MAX;
                    return true;
                default:
                    return false;
            }
#ifdef CONFIG_M17
        case SETTINGS_M17:
            *max = 15;
            return (ui_state.menu_selected == M17_CAN);
#endif
        case SETTINGS_FM:
            switch (ui_state.menu_selected)
            {
                case FM_SQUELCH:
                    /* -61 to -127 dBm, typed without the minus */
                    *min = 61;
                    *max = 127;
                    *zero = true;
                    return true;
                case FM_POWER:
                    *min = 1;
                    *max = 5;
                    return true;
                default:
                    return false;
            }
#if defined(CONFIG_VOX) || defined(CONFIG_SCAN)
        case SETTINGS_RADIO:
            switch (_ui_radioItemAt(SETTINGS_RADIO, ui_state.menu_selected))
            {
#ifdef CONFIG_VOX
                case R_VOX:
                    *max = VOX_LEVELS;
                    return true;
                case R_VOX_DELAY:
                    *min = 1;
                    *max = 3;
                    return true;
#endif
                case R_AUTO_LOCK:
                    *min = 5;
                    *max = 255;
                    *zero = true;
                    return true;
                case R_LOW_BAT:
                    *min = 1;
                    *max = 50;
                    *zero = true;
                    return true;
#ifdef CONFIG_SCAN
                case R_SCAN_LO:
                case R_SCAN_HI:
                case R_DW_FREQ:
#ifdef CONFIG_TRIPLE_WATCH
                case R_TW_FREQ:
#endif
                    /* In 100 Hz: 4625625 is 462.5625 MHz */
                    *min = 1000000;
                    *max = 9999999;
                    *zero = true;
                    return true;
#endif
                default:
                    return false;
            }
#endif
#ifdef CONFIG_DMR_TX
        case SETTINGS_DMR:
            switch (ui_state.menu_selected)
            {
                case DMR_TX_CC:
                    *max = 15;
                    return true;
                case DMR_TX_TG:
                case DMR_TX_ID:
                    *min = 1;
                    *max = DMR_TX_ID_MAX;
                    return true;
                case DMR_POWER:
                    *min = 1;
                    *max = 5;
                    return true;
                default:
                    return false;
            }
#endif
#ifdef CONFIG_DPMR
        case SETTINGS_DPMR:
            switch (ui_state.menu_selected)
            {
                case DPMR_CODE:
                    *max = 63;
                    return true;
#ifdef CONFIG_DPMR_TX
                case DPMR_TX_CODE:
                    *max = 63;
                    return true;
                case DPMR_TX_TO:
                case DPMR_TX_ID:
                    *min = 1;
                    *max = 9999999;
                    return true;
                case DPMR_POWER:
                    *min = 1;
                    *max = 5;
                    return true;
#endif
                default:
                    return false;
            }
#endif
#ifdef CONFIG_NXDN_RX
        case SETTINGS_NXDN:
            switch (ui_state.menu_selected)
            {
                case NXDN_RAN:
                    *max = 63;
                    return true;
#ifdef CONFIG_NXDN_TX
                case NXDN_TX_RAN:
                    *max = 63;
                    return true;
                case NXDN_TX_TG:
                case NXDN_TX_ID:
                    *min = 1;
                    *max = 65535;
                    return true;
                case NXDN_POWER:
                    *min = 1;
                    *max = 5;
                    return true;
#endif
                default:
                    return false;
            }
#endif
#ifdef CONFIG_P25_TX
        case SETTINGS_P25:
            switch (ui_state.menu_selected)
            {
                case P25_TX_TG:
                    *min = 1;
                    *max = 65535;
                    return true;
                case P25_TX_ID:
                    *min = 1;
                    *max = P25_TX_ID_MAX;
                    return true;
                case P25_POWER:
                    *min = 1;
                    *max = 5;
                    return true;
                default:
                    return false;
            }
#endif
        default:
            return false;
    }
}

static void _ui_menuNumberSet(uint32_t value, bool *sync_rtx)
{
    switch (state.ui_screen)
    {
        case SETTINGS_DISPLAY:
            switch (ui_state.menu_selected)
            {
#ifdef CONFIG_SCREEN_BRIGHTNESS
                case D_BRIGHTNESS:
                    state.settings.brightness = value;
                    display_setBacklightLevel(state.settings.brightness);
                    break;
#endif
                case D_TIMER:
                    state.settings.display_timer = _ui_timerFromTyped(value);
                    break;
                case D_DIM_TIMER:
                    state.settings.dimTimer = _ui_timerFromTyped(value);
                    break;
                case D_DIM_LEVEL:
                    state.settings.dimLevel = (uint8_t)value;
                    break;
                default:
                    break;
            }
            break;
#ifdef CONFIG_M17
        case SETTINGS_M17:
            state.settings.m17_can = value;
            *sync_rtx = true;
            break;
#endif
        case SETTINGS_FM:
            switch (ui_state.menu_selected)
            {
                case FM_SQUELCH:
                    state.settings.sqlLevel = _ui_squelchFromTyped(value);
                    break;
                case FM_POWER:
                    state.channel.power = _ui_powerFromTyped(value);
                    break;
                default:
                    break;
            }
            *sync_rtx = true;
            break;
#if defined(CONFIG_VOX) || defined(CONFIG_SCAN)
        case SETTINGS_RADIO:
            switch (_ui_radioItemAt(SETTINGS_RADIO, ui_state.menu_selected))
            {
#ifdef CONFIG_VOX
                case R_VOX:
                    state.settings.voxLevel = value;
                    break;
                case R_VOX_DELAY:
                    state.settings.voxDelay = _ui_voxDelayFromTyped(value);
                    break;
#endif
                case R_AUTO_LOCK:
                    state.settings.autoLock = (uint8_t)value;
                    break;
                case R_LOW_BAT:
                    state.settings.lowBatPct = (uint8_t)value;
                    break;
#ifdef CONFIG_SCAN
                /* Typed in 100 Hz; 0 or out of the bands: not set */
                case R_SCAN_LO:
                    state.settings.scanRangeLo = _ui_typedFreq(value);
                    break;
                case R_SCAN_HI:
                    state.settings.scanRangeHi = _ui_typedFreq(value);
                    break;
                case R_DW_FREQ:
                    _ui_dwSetFreq(1, _ui_typedFreq(value));
                    break;
#ifdef CONFIG_TRIPLE_WATCH
                case R_TW_FREQ:
                    _ui_dwSetFreq(2, _ui_typedFreq(value));
                    break;
#endif
#endif
                default:
                    break;
            }
            *sync_rtx = true;
            break;
#endif
#ifdef CONFIG_DMR_TX
        case SETTINGS_DMR:
            switch (ui_state.menu_selected)
            {
                case DMR_TX_CC:
                    state.settings.dmrTxCc = (uint8_t)(value + 1);
                    break;
                case DMR_TX_TG:
                    state.settings.dmrTxTg = value;
                    break;
                case DMR_TX_ID:
                    state.settings.dmrTxId = value;
                    break;
                case DMR_POWER:
                    state.channel.power = _ui_powerFromTyped(value);
                    break;
                default:
                    break;
            }
            *sync_rtx = true;
            break;
#endif
#ifdef CONFIG_DPMR
        case SETTINGS_DPMR:
            switch (ui_state.menu_selected)
            {
                case DPMR_CODE:
                    state.settings.dpmrCode = (uint8_t)(value + 1);
                    _ui_dpmrApplySettings();
                    break;
#ifdef CONFIG_DPMR_TX
                case DPMR_TX_CODE:
                    state.settings.dpmrTxCode = (uint8_t)(value + 1);
                    break;
                case DPMR_TX_TO:
                case DPMR_TX_ID: {
                    // n000000 is no radio's: more digits follow
                    uint32_t id = dpmrTx_fromNumber(value);
                    if (id == 0)
                        return;
                    if (ui_state.menu_selected == DPMR_TX_TO)
                        state.settings.dpmrTxTo = id;
                    else
                        state.settings.dpmrTxId = id;
                    break;
                }
                case DPMR_POWER:
                    state.channel.power = _ui_powerFromTyped(value);
                    break;
#endif
                default:
                    break;
            }
            *sync_rtx = true;
            break;
#endif
#ifdef CONFIG_NXDN_RX
        case SETTINGS_NXDN:
            switch (ui_state.menu_selected)
            {
                case NXDN_RAN:
                    state.settings.nxdnRan = (uint8_t)(value + 1);
                    _ui_nxdnApplySettings();
                    break;
#ifdef CONFIG_NXDN_TX
                case NXDN_TX_RAN:
                    state.settings.nxdnTxRan = (uint8_t)(value + 1);
                    break;
                case NXDN_TX_TG:
                    state.settings.nxdnTxTg = (uint16_t)value;
                    break;
                case NXDN_TX_ID:
                    state.settings.nxdnTxId = (uint16_t)value;
                    break;
                case NXDN_POWER:
                    state.channel.power = _ui_powerFromTyped(value);
                    break;
#endif
                default:
                    break;
            }
            *sync_rtx = true;
            break;
#endif
#ifdef CONFIG_P25_TX
        case SETTINGS_P25:
            switch (ui_state.menu_selected)
            {
                case P25_TX_TG:
                    state.settings.p25TxTg = (uint16_t)value;
                    break;
                case P25_TX_ID:
                    state.settings.p25TxId = value;
                    break;
                case P25_POWER:
                    state.channel.power = _ui_powerFromTyped(value);
                    break;
                default:
                    break;
            }
            *sync_rtx = true;
            break;
#endif
        default:
            break;
    }
}

/**
 * A number key on a menu item that holds a number sets it: 7 then 0 is 70.
 * Each digit is applied at once, once the number is in range; a pause,
 * another item, or a number too big starts again from the digit.
 *
 * @return true if the key was taken.
 */
static bool _ui_menuNumberKey(kbd_msg_t msg, bool *sync_rtx)
{
    if (msg.long_press || msg.repeat || !input_isNumberPressed(msg))
        return false;

    uint32_t min, max;
    bool zero;
    if (!_ui_menuNumberRange(&min, &max, &zero))
        return false;

    long long now = getTick();
    uint32_t digit = input_getPressedNumber(msg);
    uint64_t next = (uint64_t)num_entry_value * 10 + digit;
    uint32_t typed = (next > max) ? max + 1 : (uint32_t)next;
    if ((now - num_entry_tick >= NUM_ENTRY_TIMEOUT_MS)
        || (num_entry_screen != state.ui_screen)
        || (num_entry_item != ui_state.menu_selected) || (typed > max))
        typed = digit;

    num_entry_value = typed;
    num_entry_tick = now;
    num_entry_screen = state.ui_screen;
    num_entry_item = ui_state.menu_selected;

    /* Below the minimum: wait for the next digit (7 on the way to 70),
     * unless 0 is a value of its own */
    if ((typed >= min) || (zero && typed == 0))
        _ui_menuNumberSet(typed, sync_rtx);
    return true;
}

/* When a key was last pressed: Custom Keys > Auto lock counts from it */
static long long lastKeyTick;

/* Until when the status bar says the battery is low */
long long lowBatNoteUntil;

/**
 * Transmit > TX timeout: PTT held longer than that and the transmitter
 * stops, with a beep; let go of PTT and it can key up again.
 */
static void _ui_txTimeoutTick(long long now, bool ptt, bool *sync_rtx)
{
    static long long since;
    static bool stopped;
    static bool beep;

    /* Only once receiving again: the speaker's amplifier is off until the
     * transmitter is, and digital modes send what is left of the speech
     * first. Not once opStatus leaves TX: M17 sets OFF with its last frames
     * still to send, which took most of the beep. */
    if (beep && rtx_getCurrentStatus().opStatus == RX) {
        beep = false;
        vp_alarm();
    }

    if (!ptt) {
        since = 0;
        if (stopped || state.txTimedOut) {
            stopped = false;
            state.txTimedOut = false;
            *sync_rtx = true;
        }
        return;
    }
    if (since == 0) {
        since = now;
        beep = false; /* Of the transmission before */
    }
    if (state.txTimedOut && !stopped) {
        /* FM stopped it itself (OpMode_FM.cpp) */
        stopped = true;
#ifdef CONFIG_TX_GUARD
        /* Or the radio did, and says why */
        _ui_keyNote(radio_txWhy() != NULL ? radio_txWhy() : "Time limit");
#endif
        beep = true;
        return;
    }
    uint8_t n = state.settings.txTimeout;
    if (stopped || n == 0 || n > n_tx_timeouts)
        return;
    if (now - since >= (long long)tx_timeouts[n - 1] * 1000) {
        stopped = true;
        state.txTimedOut = true;
        *sync_rtx = true;
        beep = true;
#ifdef CONFIG_TX_GUARD
        _ui_keyNote("Time limit");
#endif
    }
}

/**
 * Transmit > Busy lockout: a low beep as PTT is refused, once until it is let
 * go. Not transmitting then, so it goes to the speaker only.
 */
static void _ui_txBusyTick(bool ptt)
{
    static bool refused;
    bool now = ptt && state.txBusy && (rtx_getCurrentStatus().opStatus != TX);

    if (now && !refused)
        vp_refused();
    refused = now;
}

/** Custom Keys > Auto lock: the keys lock after that long without a key */
static void _ui_autoLockTick(long long now, bool ptt)
{
    if (state.settings.autoLock == 0 || ui_state.input_locked || ptt)
        return;
    if ((state.ui_screen != MAIN_VFO) && (state.ui_screen != MAIN_MEM))
        return;
    if (lastKeyTick == 0)
        lastKeyTick = now;
    if (now - lastKeyTick >= (long long)state.settings.autoLock * 1000)
        ui_state.input_locked = true;
}

/**
 * General > Low battery: at that charge or below, a beep and a note on the
 * status bar for a few seconds, once until it charges a little. The beep
 * waits for the end of a transmission: the speaker is off during one.
 */
static void _ui_lowBatTick(long long now, bool ptt)
{
    static bool warned;
    static bool beep;
    uint8_t pct = state.settings.lowBatPct;

    if (beep && !ptt && rtx_getCurrentStatus().opStatus == RX) {
        beep = false;
        vp_alarm();
    }
    if (pct == 0 || state.charge > pct + 3) {
        warned = false;
        return;
    }
    if (!warned && state.charge <= pct) {
        warned = true;
        lowBatNoteUntil = now + 5000;
        beep = true;
    }
}

/** Leaving VFO mode for a channel: the VFO kept, its mode's too */
static void _ui_keepVfo(void)
{
    state.vfo_channel = state.channel;
#ifdef UI_MEMORY_BY_MODE
    if(state.channel.mode <= UI_MODE_MAX)
    {
        vfoOfMode[state.channel.mode] = state.channel;
        vfoOfModeSet[state.channel.mode] = true;
    }
#endif
}

/**
 * Before the screen changes by itself (PTT, low battery, a mode asked for by
 * the PC): the spectrum view or fast copy gives the radio back. Without it
 * FM neither receives nor transmits any more.
 */
static void _ui_leaveBorrowed(bool *sync_rtx)
{
    (void)sync_rtx;
#ifdef CONFIG_SPECTRUM
    if(state.ui_screen == SPECTRUM)
    {
        spectrum_stop();
        state.ui_screen = ui_state.last_main_state;
    }
#endif
#ifdef CONFIG_FAST_COPY
    if(state.ui_screen == FAST_COPY)
        _ui_fastCopyCancel(sync_rtx);
#endif
}

/** VFO to memory mode (red, or a key's Chan/VFO) */
static void _ui_toMemory(bool *sync_rtx)
{
#ifdef CONFIG_SIDES
    if(_ui_sideToggle(sync_rtx))
        return;
#endif
    _ui_keepVfo();
#ifdef UI_MEMORY_BY_MODE
    int result = _ui_fsm_enterMemory(sync_rtx);
#else
    int result = _ui_fsm_loadChannel(state.channel_index, sync_rtx);
#endif
    // Read successful and channel is valid
    if(result != -1)
    {
        state.ui_screen = MAIN_MEM;
        vp_announceChannelName(&state.channel, state.channel_number,
                               vp_getVoiceLevelQueueFlags());
    }
}

/** Memory to VFO mode */
static void _ui_toVfo(bool *sync_rtx)
{
#ifdef CONFIG_SIDES
    if(_ui_sideToggle(sync_rtx))
        return;
#endif
    if(_ui_zoneLocked("Cannot go to VFO in zone"))
        return;
#ifdef UI_MEMORY_BY_MODE
    // Remembered for coming back in this mode
    if(state.channel.mode <= UI_MODE_MAX)
        memoryIndexOfMode[state.channel.mode] = state.channel_index;
    _ui_fsm_vfoOfMode();
#endif
    state.channel = state.vfo_channel;
    *sync_rtx = true;
    state.ui_screen = MAIN_VFO;
}

#ifdef UI_TOOLS
#if defined(CONFIG_FAST_COPY) || defined(CONFIG_SPECTRUM)
/**
 * For a tool of one mode, picked from the menu: back to the main screen, in
 * that mode; from another mode's channel to the VFO of it.
 *
 * @param locked: said when a zone keeps it from the VFO.
 * @param vfo: the tool ends on the VFO, so not in a zone at all.
 * @return false if it cannot run, the reason shown on the main screen.
 */
static bool _ui_toolMode(uint8_t mode, const char *locked, bool vfo,
                         bool *sync_rtx)
{
    state.ui_screen = ui_state.last_main_state;
    bool here = (state.channel.mode == mode);
    if((vfo || !here) && _ui_zoneLocked(locked))
        return false;
    if(here)
        return true;
    if(!_ui_modeOn(mode))
    {
        _ui_keyNote("That mode is turned off");
        return false;
    }
    if(state.ui_screen == MAIN_MEM)
        _ui_toVfo(sync_rtx);
    _ui_setMode(mode, sync_rtx, vp_getVoiceLevelQueueFlags());
    ui_state.last_main_state = state.ui_screen;
    return state.channel.mode == mode;
}
#endif

#ifdef CONFIG_FAST_COPY
static void _ui_toolCopy(uint8_t mode, bool *sync_rtx)
{
    if(!_ui_toolMode(mode, "Cannot fast copy in zone", true, sync_rtx))
        return;
#ifdef CONFIG_SCAN
    _ui_rangeOpen(true);
#else
    _ui_fastCopyBegin(sync_rtx);
#endif
}
#endif

/** Green on an item of Menu > Tools */
static void _ui_toolOpen(uint8_t item, bool *sync_rtx)
{
    switch(item)
    {
#ifdef CONFIG_FAST_COPY
        case TL_COPY_FM:
            _ui_toolCopy(OPMODE_FM, sync_rtx);
            break;
#ifdef CONFIG_DMR_RX
        case TL_COPY_DMR:
            _ui_toolCopy(OPMODE_DMR, sync_rtx);
            break;
#endif
#ifdef CONFIG_NXDN_RX
        case TL_COPY_NXDN:
            _ui_toolCopy(OPMODE_NXDN, sync_rtx);
            break;
#endif
#ifdef CONFIG_P25_RX
        case TL_COPY_P25:
            _ui_toolCopy(OPMODE_P25, sync_rtx);
            break;
#endif
#ifdef CONFIG_FAST_COPY_ALL
        case TL_COPY_DSTAR:
            _ui_toolCopy(OPMODE_DSTAR, sync_rtx);
            break;
        case TL_COPY_YSF:
            _ui_toolCopy(OPMODE_YSF, sync_rtx);
            break;
        case TL_COPY_DPMR:
            _ui_toolCopy(OPMODE_DPMR, sync_rtx);
            break;
#endif
        case TL_TONE_SCAN:
        {
            if(!_ui_toolMode(OPMODE_FM, "Zone: pick an FM channel", false,
                             sync_rtx))
                break;
            const char *why = _ui_toneScanWhyNot();
            if(why != NULL)
                _ui_keyNote(why);
            else
                _ui_toneScanOpen();
            break;
        }
#endif
#ifdef CONFIG_SCAN
        case TL_SCAN:
            // What to scan is asked there, in memory mode too
            state.ui_screen = ui_state.last_main_state;
            _ui_scanStop();
            _ui_rangeOpen(false);
            break;
#endif
#ifdef CONFIG_FOX_HUNT
        case TL_FOX_HUNT:
            state.ui_screen = ui_state.last_main_state;
            _ui_scanStop();
            _ui_foxOpen();
            *sync_rtx = true;
            break;
#endif
#ifdef CONFIG_SPECTRUM
        case TL_SPECTRUM:
            if(_ui_toolMode(OPMODE_FM, "No spectrum view in zone", true,
                            sync_rtx))
                _ui_spectrumOpen();
            break;
#endif
#ifdef CONFIG_TETRA
        case TL_FINDER:
            _ui_tetraFinderOpen(true);
            break;
        case TL_FIELD_TEST:
            ui_state.menu_selected = 0;
            state.ui_screen = TETRA_FIELD_TEST;
            break;
#endif
#ifdef CONFIG_NEARBY
        case TL_NEARBY:
#ifdef CONFIG_SCAN
            if(ui_state.scan_on)
                _ui_scanStop();
#endif
            nearby_open();
            break;
#endif
#ifdef CONFIG_SELFTEST
        case TL_SELF_TEST:
            _ui_selfTestOpen();
            break;
#endif
#if defined(CONFIG_VOX) && defined(CONFIG_MIC_TEST)
        case TL_MIC_TEST:
            // The level is measured only while the microphone is captured
            _ui_micTestReset();
            micTestOn = true;
            audio_setMicMonitor(true);
            state.ui_screen = MIC_TEST;
            break;
#endif
        default:
            break;
    }
}
#endif

#ifdef CONFIG_NEARBY
/** A channel by its place in the whole list, as Menu > Channels picks one */
static void _ui_goToChannel(uint16_t pos, bool *sync_rtx)
{
    // If we were in VFO mode, save VFO channel
    if(ui_state.last_main_state == MAIN_VFO)
        _ui_keepVfo();
    const bool zone = state.bank_enabled;
    state.bank_enabled = false;
    if(_ui_fsm_loadChannel((int16_t)pos, sync_rtx) != -1)
    {
        state.ui_screen = MAIN_MEM;
        ui_state.last_main_state = MAIN_MEM;
    }
    else
    {
        state.bank_enabled = zone;
        state.ui_screen = ui_state.last_main_state;
        _ui_keyNote("That mode is not available");
    }
}
#endif

void ui_updateFSM(bool *sync_rtx)
{
    // A sound setting's preview, after the menu was drawn
    _ui_radioPreviewTick();
#if defined(CONFIG_VOX) && defined(CONFIG_MIC_TEST)
    // Left the mic test, by any key or by PTT: capture stops
    if(micTestOn && (state.ui_screen != MIC_TEST))
    {
        audio_setMicMonitor(false);
        micTestOn = false;
    }
#endif
#ifdef CONFIG_CHLIST_EDIT
    // The channel list being written, once its page is on the screen
    _ui_chlTick();
#endif
#ifdef CONFIG_TETRA
    _ui_tetraVfoFilter();
#ifdef CONFIG_DMR_RX
    _ui_vfoCodesRestore();
#endif
#endif
#ifdef CONFIG_NXDN_RX
    _ui_nxdnVfoRate(sync_rtx);
#endif

#if !defined(PLATFORM_TTWRPLUS)
    // The side key's menu, not latched, goes when the side key is up, even
    // if its release was not seen as an event: switching to P25 from it,
    // the menu stayed on screen until the side key was pressed again
    if(macro_menu && !macro_latched && !(kbd_getKeys() & KEY_MONI))
    {
        macro_menu = false;
        redraw_needed = true;
    }
#endif

#ifdef CONFIG_SCAN_LOOK
    _ui_scanLookTick(sync_rtx);
#endif
#ifdef CONFIG_SSTV_TX
    _ui_sendPictureTick(sync_rtx);
#endif
#ifdef CONFIG_FOX_HUNT
    // Its own pace: faster than the status' events
    if(_ui_foxTick(getTick(), sync_rtx) && !standby)
        redraw_needed = true;
#endif

    // Check for events
    if(evQueue_wrPos == evQueue_rdPos) return;

    // Pop an event from the queue
    uint8_t newTail = (evQueue_rdPos + 1) % MAX_NUM_EVENTS;
    event_t event   = evQueue[evQueue_rdPos];
    evQueue_rdPos   = newTail;

#ifdef CONFIG_CHEDITS
    // A change to the memory channel by the last event: kept
    _ui_noteChannelEdit();
#endif

    // There is some event to process, we need an UI redraw.
    // UI redraw request is cancelled if we're in standby mode.
    redraw_needed = true;
    if(standby) redraw_needed = false;

    // Check if battery has enough charge to operate.
    // Check is skipped if there is an ongoing transmission, since the voltage
    // drop caused by the RF PA power absorption causes spurious triggers of
    // the low battery alert.
    bool txOngoing = platform_getPttStatus();
    // By VOX or the PC as well
    bool txNow = txOngoing || (rtx_getCurrentStatus().opStatus == TX);
#if !defined(PLATFORM_TTWRPLUS)
    // Left again once charged a little: not back and forth around 0 %
    bool lowBat = (state.charge <= 0)
               || ((state.ui_screen == LOW_BAT) && (state.charge < 5));
    if ((!state.emergency) && (!txNow) && !lowBat
        && (state.ui_screen == LOW_BAT))
    {
        state.ui_screen = (ui_state.last_main_state == MAIN_MEM) ? MAIN_MEM
                                                                 : MAIN_VFO;
        state.txDisable = false;
        *sync_rtx = true;
    }
    if ((!state.emergency) && (!txNow) && lowBat)
    {
        #ifdef CONFIG_FAST_COPY
        _ui_toneScanEnd();
        #endif
        // No transmitting from here, until a key is pressed
        if(state.ui_screen != LOW_BAT)
        {
            // Back to the main screen it came from, nothing half typed
            _ui_leaveBorrowed(sync_rtx);
            if(state.ui_screen == MAIN_MEM)
                ui_state.last_main_state = MAIN_MEM;
            else if((state.ui_screen == MAIN_VFO)
                    || (state.ui_screen == MAIN_VFO_INPUT))
                ui_state.last_main_state = MAIN_VFO;
            ui_state.edit_mode = false;
            macro_menu = false;
            macro_latched = false;
            state.txDisable = true;
            *sync_rtx = true;
        }
        state.ui_screen = LOW_BAT;
        if(event.type == EVENT_KBD && event.payload)
        {
            state.ui_screen = (ui_state.last_main_state == MAIN_MEM)
                            ? MAIN_MEM : MAIN_VFO;
            state.emergency = true;
            state.txDisable = false;
            *sync_rtx = true;
        }
        return;
    }
#endif // PLATFORM_TTWRPLUS

    // Transmitting (PTT or VOX) stops a replay or a saved call playing: it
    // would go on over the transmission
    static bool wasTx = false;
    bool nowTx = txNow;
    if(nowTx && !wasTx)
    {
        #ifdef CONFIG_REPLAY
        replay_stop();
        #endif
        #ifdef CONFIG_TETRA_CALLREC
        uint32_t seq;
        uint16_t played, length;
        if(tetraCallRec_playing(&seq, &played, &length))
            tetraCallRec_stop();
        #endif
    }
    wasTx = nowTx;

    // Unlatch and exit from macro menu on PTT press
    if(macro_latched && txOngoing)
    {
        macro_latched = false;
        macro_menu = false;
    }

    // PTT on any other screen (menus, lists, settings): back to the main
    // screen, transmit allowed. Not in the self test, which shows PTT
    bool onMain = (state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM);
    #ifdef CONFIG_BCAST_FM
    onMain = onMain || (state.ui_screen == BCAST_FM);
    #endif
    #ifdef CONFIG_SELFTEST
    onMain = onMain || (state.ui_screen == SELF_TEST);
    #endif
    #ifdef CONFIG_SSTV_TX
    // PTT stops a picture being sent, and sends no voice from its screen
    onMain = onMain || (state.ui_screen == PICTURE_SEND);
    #endif
    #ifdef CONFIG_FOX_HUNT
    // The fox hunt stays: nothing is sent by a PTT pressed while walking
    onMain = onMain || (state.ui_screen == FOX_HUNT);
#endif
    #ifdef CONFIG_SATELLITES
    // A satellite's page never transmits: PTT there would go out on the
    // channel underneath, not on the uplink shown
    if (state.ui_screen == SATELLITE_VIEW) {
        onMain = true; // stay
        if (!state.txDisable) {
            state.txDisable = true;
            *sync_rtx = true;
        }
    }
    #endif
    if(txOngoing && !onMain && (state.ui_screen != LOW_BAT))
    {
        _ui_leaveBorrowed(sync_rtx);
        state.ui_screen = (ui_state.last_main_state == MAIN_MEM) ? MAIN_MEM
                                                                 : MAIN_VFO;
        ui_state.edit_mode = false;
        macro_menu = false;
        state.txDisable = false;
        *sync_rtx = true;
    }

    _ui_takeModeRequest(txOngoing, sync_rtx);
    _ui_takeSettingsChange(sync_rtx);
    _ui_leaveModeOff(sync_rtx);
    #ifdef CONFIG_FAST_COPY
    _ui_toneScanTick();
    #endif

    long long now = getTick();
    // Process pressed keys
    if(event.type == EVENT_KBD)
    {
        kbd_msg_t msg;
        msg.value = event.payload;
        bool f1Handled = false;
        lastKeyTick = now;
        enum vpQueueFlags queueFlags = vp_getVoiceLevelQueueFlags();
#ifdef CONFIG_KEY_REPEAT
        // Up or down kept pressed repeats in menus and lists only
        if(msg.repeat && !_ui_repeatScreen())
            return;
#endif
#if defined(CONFIG_P1_KEY) && defined(CONFIG_PROG_KEYS)
        // P1, as Custom Keys says, on any screen, without waking the
        // display (not in the self test, which shows the key)
        if((state.ui_screen != SELF_TEST) && _ui_p1Key(msg, sync_rtx))
            return;
#endif
        // If we get out of standby, we ignore the kdb event
        // unless is the MONI key for the MACRO functions
        if (_ui_exitStandby(now) && !(msg.keys & KEY_MONI))
            return;
#ifdef CONFIG_SELFTEST
        // The self test takes every key, the side key too
        if(state.ui_screen == SELF_TEST)
        {
            _ui_selfTestKey(msg);
            return;
        }
#endif
        // If MONI is pressed, activate MACRO functions
        bool moniPressed = msg.keys & KEY_MONI;
        if((moniPressed || macro_latched) && !txNow)
        {
            macro_menu = true;

            if(state.settings.macroMenuLatch == 1)
            {
                // long press moni on its own latches function.
                if (moniPressed && msg.long_press && !macro_latched)
                {
                    macro_latched = true;
                    vp_beep(BEEP_FUNCTION_LATCH_ON, LONG_BEEP);
                }
                else if (moniPressed && macro_latched)
                {
                    macro_latched = false;
                    vp_beep(BEEP_FUNCTION_LATCH_OFF, LONG_BEEP);
                }
            }

            _ui_fsm_menuMacro(msg, sync_rtx);
            return;
        }
        else
        {
            macro_menu = false;
        }
#if defined(PLATFORM_TTWRPLUS)
        // T-TWR Plus has no KEY_MONI, using KEY_VOLDOWN long press instead
        if ((msg.keys & KEY_VOLDOWN) && msg.long_press)
        {
            macro_menu = true;
            macro_latched = true;
        }
#endif // PLA%FORM_TTWRPLUS

        if(state.tone_enabled && !(msg.keys & KEY_HASH))
        {
            state.tone_enabled = false;
            *sync_rtx = true;
        }

#ifdef CONFIG_DTMF
        // Keypad keys while transmitting: DTMF
        if(_ui_dtmfKey(msg))
            return;
#endif
        // Transmitting: no key moves the transmission to another channel,
        // mode or frequency
        if(txNow && (state.ui_screen == MAIN_VFO
                     || state.ui_screen == MAIN_MEM))
            return;
#ifdef CONFIG_PROG_KEYS
        // P2: instant replay, or what Custom Keys > P2 key says
        if(_ui_p2Key(msg, sync_rtx))
            return;
#endif

        int priorUIScreen = state.ui_screen;
        if(state.ui_screen <= SETTINGS_KEYMAP)
            menuSelOfScreen[state.ui_screen] = ui_state.menu_selected;
        if(state.ui_screen == SETTINGS_RADIO)
            menuSelOfGroup[_ui_radioGroup % RG_COUNT] = ui_state.menu_selected;
        // A number typed on a menu item holding one sets it
        if(!_ui_menuNumberKey(msg, sync_rtx))
        switch(state.ui_screen)
        {
            // VFO screen
            case MAIN_VFO:
            {
                // Enable Tx in MAIN_VFO mode
                if (state.txDisable)
                {
                    state.txDisable = false;
                    *sync_rtx = true;
                }

                // Break out of the FSM if the keypad is locked but allow the
                // use of the hash key in FM mode for the 1750Hz tone.
                bool skipLock =  (state.channel.mode == OPMODE_FM)
                              && (msg.keys == KEY_HASH);

                if ((ui_state.input_locked == true) && (skipLock == false))
                    break;
#ifdef CONFIG_SCAN
                if (!ui_state.input_locked && _ui_dwKey(msg, sync_rtx))
                    break;
#endif

                if(ui_state.edit_mode)
                {
                    #ifdef CONFIG_M17
                    if(state.channel.mode == OPMODE_M17)
                    {
                        if(msg.keys & KEY_ENTER)
                        {
                            _ui_textInputConfirm(ui_state.new_callsign);
                            // Save selected dst ID and disable input mode
                            strncpy(state.settings.m17_dest, ui_state.new_callsign, 10);
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                            vp_announceM17Info(NULL,  ui_state.edit_mode,
                                               queueFlags);
                        }
                        else if(msg.keys & KEY_HASH)
                        {
                            // Save selected dst ID and disable input mode
                            strncpy(state.settings.m17_dest, "", 1);
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                            vp_announceM17Info(NULL,  ui_state.edit_mode,
                                               queueFlags);
                        }
                        else if(msg.keys & KEY_ESC)
                            // Discard selected dst ID and disable input mode
                            ui_state.edit_mode = false;
                        else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            _ui_textInputDel(ui_state.new_callsign);
                        else if(input_isCharPressed(msg))
                            _ui_textInputKeypad(ui_state.new_callsign, 9, msg, true);
                        break;
                    }
                    #endif
                }
                else
                {
                    #ifdef CONFIG_SCAN
                    if(_ui_scanKey(msg, sync_rtx))
                    {
                        // Scanning: up, down, or stop
                    }
                    else
                    #ifdef CONFIG_SIDES
                    if(_ui_sideKeys(msg, sync_rtx))
                    {
                        // Dual-Watch, B or C picked
                    }
                    else
                    #endif
                    #endif
                    #ifdef CONFIG_TETRA
                    if(_ui_tetraKeys(msg))
                    {
                        // TETRA filter, hold, line 1 or recent calls
                    }
                    else
                    #endif
                    #ifdef CONFIG_DMR_RX
                    if(_ui_dmrKeys(msg))
                    {
                        // DMR filters or recent calls
                    }
                    else
                    #endif
                    #ifdef CONFIG_UI_FM_SCREEN
                    if(_ui_vfoNumberKeys(msg, sync_rtx))
                    {
                        // A frequency typed on release, or a long shortcut
                    }
                    else
                    #endif
                    #ifdef CONFIG_FAST_COPY
                    if(_ui_fastCopyKey(msg, sync_rtx))
                    {
                        // Long *: read a nearby radio
                    }
                    else
                    #endif
                    #ifdef CONFIG_PROG_KEYS
                    if(_ui_redKey(msg, sync_rtx))
                    {
                        // Red: its short or long action
                    }
                    else
                    #endif
                    if(msg.keys & KEY_ENTER)
                    {
                        // Save current main state
                        ui_state.last_main_state = state.ui_screen;
                        // Open Menu
                        state.ui_screen = MENU_TOP;
                        // The selected item will be announced when the item is first selected.
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        _ui_toMemory(sync_rtx);
                    }
                    else if(msg.keys & KEY_HASH)
                    {
                        #if defined(CONFIG_M17) && !defined(CONFIG_NO_TX)
                        // Only enter edit mode when using M17
                        if(state.channel.mode == OPMODE_M17)
                        {
                            // Enable dst ID input
                            ui_state.edit_mode = true;
                            // Reset text input variables
                            _ui_textInputReset(ui_state.new_callsign,
                                    sizeof(ui_state.new_callsign));
                            vp_announceM17Info(NULL,  ui_state.edit_mode,
                                               queueFlags);
                        }
                        else
                        #endif
                        {
                            if(!state.tone_enabled)
                            {
                                state.tone_enabled = true;
                                *sync_rtx = true;
                            }
                        }
                    }
#ifdef CONFIG_SCAN
                    else if(_ui_dwVfoOther() && (msg.keys & (KEY_UP | KNOB_RIGHT
                                                         | KEY_DOWN | KNOB_LEFT)))
                    {
                        /* B picked: up and down tune B */
                        freq_t f = freqStep_next(_ui_dwFreq(&state, state.dwSide),
                                                 freq_steps[state.step_index],
                                                 (msg.keys & (KEY_UP
                                                              | KNOB_RIGHT))
                                                     ? 1 : -1);
                        if(_ui_freq_check_limits(f))
                        {
                            _ui_dwSetFreq(state.dwSide, f);
                            *sync_rtx = true;
                        }
                    }
#endif
                    else if(msg.keys & (KEY_UP | KNOB_RIGHT
                                        | KEY_DOWN | KNOB_LEFT))
                    {
                        // One step up or down, the transmit shift kept
                        int dir = (msg.keys & (KEY_UP | KNOB_RIGHT)) ? 1 : -1;
                        freq_t from = state.channel.rx_frequency;
                        freq_t rx = freqStep_next(from,
                                                  freq_steps[state.step_index],
                                                  dir);
                        freq_t tx = rx + (state.channel.tx_frequency - from);
                        if(_ui_freq_check_limits(rx)
                           && _ui_freq_check_limits(tx))
                        {
                            state.channel.rx_frequency = rx;
                            state.channel.tx_frequency = tx;
                            airBand_follow(&state.channel, from);
                            *sync_rtx = true;
                            vp_announceFrequencies(state.channel.rx_frequency,
                                                   state.channel.tx_frequency,
                                                   queueFlags);
                        }
                    }
                    else if(msg.keys & KEY_F1)
                    {
                        if (state.settings.vpLevel > vpBeep)
                        {// quick press repeat vp, long press summary.
                            if (msg.long_press)
                                vp_announceChannelSummary(&state.channel, 0,
                                                          state.bank, vpAllInfo);
                            else
                                vp_replayLastPrompt();
                            f1Handled = true;
                        }
                    }
                    else if(input_isNumberPressed(msg))
                    {
                        // Open Frequency input screen
                        state.ui_screen = MAIN_VFO_INPUT;
                        // Reset input position and selection
                        ui_state.input_position = 1;
                        ui_state.input_set = SET_RX;
                        // do not play  because we will also announce the number just entered.
                        vp_announceInputReceiveOrTransmit(false, vpqInit);
                        vp_queueInteger(input_getPressedNumber(msg));
                        vp_play();

                        ui_state.new_rx_frequency = 0;
                        ui_state.new_tx_frequency = 0;
                        // Save pressed number to calculare frequency and show in GUI
                        ui_state.input_number = input_getPressedNumber(msg);
                        // Calculate portion of the new frequency
                        ui_state.new_rx_frequency = _ui_freq_add_digit(ui_state.new_rx_frequency,
                                                                       ui_state.input_position,
                                                                       ui_state.input_number);
                    }
                }
            }
                break;
            // VFO frequency input screen
            case MAIN_VFO_INPUT:
                // Only the 5 typed, and held: change mode, not frequency
                if(_ui_isModeKey(msg) && (ui_state.input_set == SET_RX)
                   && (ui_state.input_position == 1)
                   && (ui_state.input_number == 5))
                {
                    state.ui_screen = _ui_typedBack();
                    _ui_cycleMode(sync_rtx, queueFlags);
                }
                #ifdef CONFIG_SCAN
                // Only the 0 typed, and held: scan in FM (no frequency
                // starts with 0)
                else if(msg.long_press && (msg.keys == KEY_0)
                        && (ui_state.input_set == SET_RX)
                        && (ui_state.input_position == 1)
                        && (ui_state.input_number == 0)
                        && (state.channel.mode == OPMODE_FM))
                {
                    state.ui_screen = _ui_typedBack();
                    _ui_scanStart(sync_rtx);
                }
                #endif
                else if(msg.keys & KEY_ENTER)
                {
                    #ifdef CONFIG_UI_FM_SCREEN
                    _ui_fsm_applyVfoFreq(sync_rtx);
                    #else
                    _ui_fsm_confirmVFOInput(sync_rtx);
                    #endif
                }
                else if(msg.keys & KEY_ESC)
                {
                    // Cancel frequency input, return to VFO mode
                    state.ui_screen = _ui_typedBack();
                }
                #ifdef CONFIG_UI_FM_SCREEN
                else if(msg.keys & (KEY_UP | KEY_DOWN))
                {
                    // No transmit frequency to switch to
                }
                #endif
                else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN)
                {
                    if(ui_state.input_set == SET_RX)
                    {
                        ui_state.input_set = SET_TX;
                        vp_announceInputReceiveOrTransmit(true, queueFlags);
                    }
                    else if(ui_state.input_set == SET_TX)
                    {
                        ui_state.input_set = SET_RX;
                        vp_announceInputReceiveOrTransmit(false, queueFlags);
                    }
                    // Reset input position
                    ui_state.input_position = 0;
                }
                else if(input_isNumberPressed(msg))
                {
                    _ui_fsm_insertVFONumber(msg, sync_rtx);
                }
                break;
            // MEM screen
            case MAIN_MEM:
                // Enable Tx in MAIN_MEM mode
                if (state.txDisable)
                {
                    state.txDisable = false;
                    *sync_rtx = true;
                }
                // Long 9 unlocks the keypad, as side key + 9 does
                if (ui_state.input_locked && msg.long_press
                    && (msg.keys == KEY_9))
                {
                    ui_state.input_locked = false;
                    break;
                }
                if (ui_state.input_locked)
                    break;
#ifdef CONFIG_SCAN
                if (_ui_dwKey(msg, sync_rtx))
                    break;
#endif
                // M17 Destination callsign input
                if(ui_state.edit_mode)
                {
                    {
                        if(msg.keys & KEY_ENTER)
                        {
                            _ui_textInputConfirm(ui_state.new_callsign);
                            // Save selected dst ID and disable input mode
                            strncpy(state.settings.m17_dest, ui_state.new_callsign, 10);
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                        }
                        else if(msg.keys & KEY_HASH)
                        {
                            // Save selected dst ID and disable input mode
                            strncpy(state.settings.m17_dest, "", 1);
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                        }
                        else if(msg.keys & KEY_ESC)
                            // Discard selected dst ID and disable input mode
                            ui_state.edit_mode = false;
                        else if(msg.keys & KEY_F1)
                        {
                            if (state.settings.vpLevel > vpBeep)
                            {
                                // Quick press repeat vp, long press summary.
                                if (msg.long_press)
                                {
                                    vp_announceChannelSummary(
                                            &state.channel,
                                            state.channel_index,
                                            state.bank,
                                            vpAllInfo);
                                }
                                else
                                {
                                    vp_replayLastPrompt();
                                }

                                f1Handled = true;
                            }
                        }
                        else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            _ui_textInputDel(ui_state.new_callsign);
                        else if(input_isCharPressed(msg))
                            _ui_textInputKeypad(ui_state.new_callsign, 9, msg, true);
                        break;
                    }
                }
                else
                {
                    #ifdef CONFIG_SCAN
                    if(_ui_scanKey(msg, sync_rtx))
                    {
                        // Scanning: up, down, or stop
                    }
                    else
                    #ifdef CONFIG_SIDES
                    if(_ui_sideKeys(msg, sync_rtx))
                    {
                        // Dual-Watch, B or C picked
                    }
                    else
                    #endif
                    #endif
                    if(_ui_memNumberKeys(msg, sync_rtx))
                    {
                        // Channel number, or a long press function
                    }
                    else
                    #ifdef CONFIG_TETRA
                    if(_ui_tetraKeys(msg))
                    {
                        // TETRA filter, hold, line 1 or recent calls
                    }
                    else
                    #endif
                    #ifdef CONFIG_DMR_RX
                    if(_ui_dmrKeys(msg))
                    {
                        // DMR filters or recent calls
                    }
                    else
                    #endif
                    #ifdef CONFIG_FAST_COPY
                    if(_ui_fastCopyKey(msg, sync_rtx))
                    {
                        // Long *: read a nearby radio
                    }
                    else
                    #endif
                    #ifdef CONFIG_PROG_KEYS
                    if(_ui_redKey(msg, sync_rtx))
                    {
                        // Red: its short or long action
                    }
                    else
                    #endif
                    if(msg.keys & KEY_ENTER)
                    {
                        // Save current main state
                        ui_state.last_main_state = state.ui_screen;
                        // Open Menu
                        state.ui_screen = MENU_TOP;
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        _ui_toVfo(sync_rtx);
                    }
                    else if(msg.keys & KEY_HASH)
                    {
                        #ifndef CONFIG_NO_TX
                        // Only enter edit mode when using M17
                        if(state.channel.mode == OPMODE_M17)
                        {
                            // Enable dst ID input
                            ui_state.edit_mode = true;
                            // Reset text input variables
                            _ui_textInputReset(ui_state.new_callsign,
                                    sizeof(ui_state.new_callsign));
                        }
                        else
                        #endif
                        {
                            if(!state.tone_enabled)
                            {
                                state.tone_enabled = true;
                                *sync_rtx = true;
                            }
                        }
                    }
                    else if(msg.keys & KEY_F1)
                    {
                        if (state.settings.vpLevel > vpBeep)
                        {// quick press repeat vp, long press summary.
                            if (msg.long_press)
                            {
                                vp_announceChannelSummary(&state.channel,
                                                          state.channel_number,
                                                          state.bank, vpAllInfo);
                            }
                            else
                            {
                                vp_replayLastPrompt();
                            }

                            f1Handled = true;
                        }
                    }
                    #ifdef CONFIG_CHLIST
                    #ifndef CONFIG_MEMZONE
                    else if(_ui_zoneKey(msg, sync_rtx))
                    {
                        // Long up or down: the next or previous zone
                    }
                    #endif
                    else if((msg.keys & (KEY_UP | KEY_DOWN | KNOB_RIGHT
                                         | KNOB_LEFT))
                            && _ui_zoneTrunkLocked())
                    {
                        // Trunked zone, roaming on: the radio picks the site
                        _ui_keyNote("Trunked: roams by itself");
                    }
                    #endif
                    else if(msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                    {
                        #ifdef UI_MEMORY_BY_MODE
                        _ui_fsm_stepMemory(1, sync_rtx);
                        #else
                        _ui_fsm_loadChannel(state.channel_index + 1, sync_rtx);
                        #endif
                        vp_announceChannelName(&state.channel,
                                               state.channel_number,
                                               queueFlags);
                    }
                    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                    {
                        #ifdef UI_MEMORY_BY_MODE
                        _ui_fsm_stepMemory(-1, sync_rtx);
                        #else
                        _ui_fsm_loadChannel(state.channel_index - 1, sync_rtx);
                        #endif
                        vp_announceChannelName(&state.channel,
                                               state.channel_number,
                                               queueFlags);
                    }
                }
                break;
            // Top menu screen
            #ifdef UI_CALL_HISTORY
            // Menu > Saved calls: each mode's calls
            case CALLS_MENU:
            {
                char entry[32];
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                {
                    if(ui_state.menu_selected > 0)
                        ui_state.menu_selected--;
                }
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                {
                    if(_ui_getCallsMenuEntry(entry, sizeof(entry),
                                             ui_state.menu_selected + 1) == 0)
                        ui_state.menu_selected++;
                }
                else if(msg.keys & KEY_ENTER)
                {
                    if(ui_state.menu_selected < HISTORY_MODES)
                        _ui_historyShow(callsMenuModes[ui_state.menu_selected],
                                        CALLS_MENU);
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            }
            #endif
            #ifdef CONFIG_DMR_RX
            // DMR recent calls: Up and Down scroll
            case DMR_RECENT:
                if(msg.long_press)
                    break;
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                {
                    if(ui_state.menu_selected > 0)
                        ui_state.menu_selected--;
                }
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                {
                    struct dmrStatus ds;
                    dmr_getStatus(&ds);
                    #ifdef CONFIG_DPMR
                    if(state.channel.mode == OPMODE_DPMR)
                    {
                        struct dpmrStatus ps;
                        dpmr_getStatus(&ps);
                        ds.nRecent = ps.nRecent;
                    }
                    #endif
                    if(ui_state.menu_selected + 1 < ds.nRecent)
                        ui_state.menu_selected++;
                }
                else if(msg.keys & (KEY_ESC | KEY_0 | KEY_ENTER))
                {
                    state.ui_screen = ui_state.last_main_state;
                }
                break;
            #endif
            #ifdef CONFIG_REPLAY_COMPACT
            case REPLAY_LIST:
                _ui_replayKey(msg);
                break;
            #endif
            #ifdef CONFIG_SPECTRUM
            case SPECTRUM:
                _ui_spectrumKey(msg, sync_rtx);
                break;
            #endif
            #ifdef CONFIG_FOX_HUNT
            case FOX_HUNT:
                _ui_foxKey(&ui_state, msg.value);
                break;
            #endif
            #ifdef CONFIG_SCAN
            // Before a VFO scan or a fast copy: from where to where
            case RANGE_SETUP:
                if(msg.long_press)
                    break;
                _ui_rangeKey(msg, sync_rtx);
                break;
            case SCAN_FOUND:
                if(msg.long_press)
                    break;
                _ui_scanFoundKey(msg, sync_rtx);
                break;
            #endif
            #ifdef CONFIG_FAST_COPY
            // Fast copy: green copies what was found, red stops
            case FAST_COPY:
                if(msg.long_press)
                    break;
                if(msg.keys & KEY_ENTER)
                {
                    struct fastCopyResult r;
                    fastCopy_get(&r);
                    if(fastCopyReading || (r.state == FAST_COPY_FOUND))
                    {
                        _ui_fastCopyApply(sync_rtx);
                        fastCopy_stop();
                    }
                }
                #ifdef CONFIG_FAST_COPY_ALL
                else if(msg.keys == KEY_STAR)
                {
                    struct fastCopyResult r;
                    fastCopy_get(&r);
                    if(fastCopyReading || (r.state == FAST_COPY_FOUND))
                    {
                        _ui_fastCopySave(sync_rtx);
                        fastCopy_stop();
                    }
                }
                #endif
                else if(msg.keys & KEY_ESC)
                {
                    _ui_fastCopyCancel(sync_rtx);
                }
                break;
            #endif
            #ifdef CONFIG_TETRA
            // The calls, heard and saved: Enter shows one in detail
            case TETRA_RECENT:
                _ui_callsKey(msg);
                break;
            // One call in detail: plays a saved one, holds its talkgroup
            case TETRA_RECENT_DETAIL:
                _ui_callDetailKey(msg);
                break;
            // TETRA finder: hunts, their settings, the networks found
            case TETRA_FINDER:
                if(msg.long_press)
                    break;
                _ui_tetraFinderKey(msg, sync_rtx);
                break;
            // A hunt: stop it, or hunt again
            case TETRA_HUNT_VIEW:
                if(msg.long_press)
                    break;
                _ui_tetraHuntKey(msg, sync_rtx);
                break;
            // The cells the hunts found: green tunes one
            case TETRA_HISTORY_VIEW:
                if(msg.long_press)
                    break;
                _ui_tetraHistoryKey(msg, sync_rtx);
                break;
#if defined(CONFIG_VOX) && defined(CONFIG_MIC_TEST)
            // Mic test: Enter clears the peak, red leaves
            case MIC_TEST:
                if(msg.long_press)
                    break;
                if(msg.keys & KEY_ENTER)
                    _ui_micTestReset();
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOOLS);
                break;
#endif
            // TETRA field test: scrolls; Enter searches for the best signal
            case TETRA_FIELD_TEST:
                if(msg.long_press)
                    break;
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                {
                    if(ui_state.menu_selected > 0)
                        ui_state.menu_selected--;
                }
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                {
                    ui_state.menu_selected++;
                }
                else if(msg.keys & KEY_ENTER)
                {
                    tetraStatus_requestSearch();
                }
#ifdef CONFIG_TETRA_RECORD
                else if(msg.keys & (KEY_1 | KEY_2))
                {
                    tetraRec_ask(msg.keys & KEY_1 ? 1 : 2);
                    ui_state.menu_selected = 0;
                }
#endif
#ifdef CONFIG_TETRA_RESTORE
                /* The audio level by hand, and the chip's other output */
                else if(msg.keys & KEY_LEFT)
                    rt950_tetraSetStep(1);
                else if(msg.keys & KEY_RIGHT)
                    rt950_tetraSetStep(-1);
                else if(msg.keys & KEY_0)
                {
                    rt950_tetraSetStep(0);
                    tetra_probeStart(false);
                }
                else if(msg.keys & KEY_7)
                {
                    tetra_probeStart(true);
                    ui_state.menu_selected = 0;
                }
                else if(msg.keys & KEY_3)
                    rt950_tetraNextTry();
#endif

                else if(msg.keys & KEY_ESC)
                {
                    _ui_menuBack(MENU_TOOLS);
                }
                break;
            #endif
            case MENU_TOP:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(menu_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(menu_num);
                else if(msg.keys & KEY_ENTER)
                {
                    switch(ui_state.menu_selected)
                    {
#ifndef CONFIG_CHLIST
                        case M_BANK:
                            state.ui_screen = MENU_BANK;
                            break;
#endif
                        case M_CHANNEL:
                            state.ui_screen = MENU_CHANNEL;
                            ui_state.channel_mode = 0;
                            break;
                        case M_CONTACTS:
                            state.ui_screen = MENU_CONTACTS;
                            break;
#ifdef CONFIG_MEMCH_MENU
                        case M_CHEDIT:
                            _ui_memoryOpen();
                            break;
#ifdef CONFIG_MEMZONE
                        case M_ZONES:
                            _ui_zonesOpen();
                            break;
#endif
#endif
#ifdef CONFIG_CHLIST_EDIT
                        case M_PROGRAM:
                            state.ui_screen = MENU_PROGRAM;
                            break;
#endif
#ifdef CONFIG_GPS
                        case M_GPS:
                            state.ui_screen = MENU_GPS;
                            break;
#endif
#ifdef CONFIG_REPLAY_COMPACT
                        case M_REPLAY:
                            ui_state.menu_selected = 0;
                            state.ui_screen = REPLAY_LIST;
                            break;
#endif
#ifdef CONFIG_BCAST_FM
                        case M_BCAST:
                            _ui_bcastOpen(sync_rtx);
                            break;
#endif
#ifdef CONFIG_WEATHER
                        case M_WEATHER:
                            _ui_weatherOpen();
                            break;
#endif
#ifdef CONFIG_FM_DATA
                        case M_APRS:
                            _ui_aprsOpen();
                            break;
                        case M_PAGERS:
                            _ui_pagerOpen();
                            break;
#ifdef CONFIG_ACARS
                        case M_AIRCRAFT:
                            _ui_aircraftOpen();
                            break;
#endif
#ifdef CONFIG_FM_SSTV
                        case M_PICTURES:
                            _ui_picturesOpen();
                            break;
#endif
#endif
#ifdef CONFIG_SATELLITES
                        case M_SATELLITES:
#ifdef CONFIG_SCAN
                            if(ui_state.scan_on)
                                _ui_scanStop();
#endif
                            sats_open();
                            break;
#endif
#ifdef UI_TOOLS
                        case M_TOOLS:
                            state.ui_screen = MENU_TOOLS;
                            break;
#endif
#ifdef CONFIG_TETRA
                        case M_MESSAGES:
                            ui_state.msg_sel = 0;
                            state.ui_screen = TETRA_MESSAGES;
                            break;
                        case M_ACTIVITY:
                            ui_state.activity_sel = 0;
                            state.ui_screen = TETRA_ACTIVITY;
                            break;
#endif

                        case M_SETTINGS:
                            state.ui_screen = MENU_SETTINGS;
                            break;
                        case M_INFO:
                            state.ui_screen = MENU_INFO;
                            break;
                        case M_ABOUT:
                            state.ui_screen = MENU_ABOUT;
                            break;
                    }
                    // Reset menu selection
                    ui_state.menu_selected = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(ui_state.last_main_state);
                break;
            // Zone menu screen
            case MENU_BANK:
            // Channel menu screen
            case MENU_CHANNEL:
            // Contacts menu screen
            case MENU_CONTACTS:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    // Using 1 as parameter disables menu wrap around
                    _ui_menuUp(1);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                {
                    if(state.ui_screen == MENU_BANK)
                    {
                        bankHdr_t bank;
                        // manu_selected is 0-based
                        // bank 0 means "All Channel" mode
                        // banks (1, n) are mapped to banks (0, n-1)
                        if(cps_readBankHeader(&bank, ui_state.menu_selected) != -1)
                            ui_state.menu_selected += 1;
                    }
                    else if(state.ui_screen == MENU_CHANNEL)
                    {
                        // The next mode, or the next channel of the mode
                        uint8_t next = ui_state.menu_selected + 1;
                        bool more = (ui_state.channel_mode == 0)
                                  ? (_ui_channelModeAt(next) >= 0)
                                  : (_ui_channelOfMode(ui_state.channel_mode - 1,
                                                       next) >= 0);
                        if(more)
                            ui_state.menu_selected = next;
                    }
                    else if(state.ui_screen == MENU_CONTACTS)
                    {
                        char name[CPS_STR_SIZE];
                        if(_ui_getContactName(name, sizeof(name),
                                              ui_state.menu_selected + 1) != -1)
                            ui_state.menu_selected += 1;
                    }
                }
                else if((state.ui_screen == MENU_CHANNEL)
                        && (ui_state.channel_mode != 0)
                        && !msg.long_press && input_isNumberPressed(msg))
                {
                    // A channel's number, typed: 1 then 2 within 1.5 s is 12
                    static uint16_t typed;
                    static long long typedAt;
                    long long now = getTick();
                    uint16_t digit = input_getPressedNumber(msg);
                    uint16_t n = (uint16_t)(typed * 10 + digit);
                    if((now - typedAt > 1500) || (n == 0) || (n > 255)
                       || (_ui_channelOfMode(ui_state.channel_mode - 1,
                                             (uint8_t)(n - 1)) < 0))
                        n = digit;
                    typedAt = now;
                    typed = n;
                    if((n > 0) && (_ui_channelOfMode(ui_state.channel_mode - 1,
                                                     (uint8_t)(n - 1)) >= 0))
                        ui_state.menu_selected = (uint8_t)(n - 1);
                }
                else if(msg.keys & KEY_ENTER)
                {
                    if(state.ui_screen == MENU_BANK)
                    {
                        bankHdr_t newbank;
                        int result = 0;
                        // If "All channels" is selected, load default bank
                        int16_t keep = -1;
                        if(ui_state.menu_selected == 0)
                        {
                            /* No zone: stay on the channel in use */
                            if(state.bank_enabled)
                                keep = (int16_t)cps_readBankData(state.bank,
                                           (uint16_t)state.channel_index);
                            else if(ui_state.last_main_state == MAIN_MEM)
                                keep = (int16_t)state.channel_index;
                            state.bank_enabled = false;
                        }
                        else
                        {
                            state.bank_enabled = true;
                            result = cps_readBankHeader(&newbank, ui_state.menu_selected - 1);
                        }
                        if(result != -1)
                        {
                            state.bank = ui_state.menu_selected - 1;
                            // If we were in VFO mode, save VFO channel
                            if(ui_state.last_main_state == MAIN_VFO)
                                _ui_keepVfo();
                            // Load bank first channel
                            _ui_fsm_loadChannel((keep < 0) ? 0 : keep,
                                                sync_rtx);
                            // Switch to MEM screen
                            state.ui_screen = MAIN_MEM;
                            zonesFromKey = false;
#ifdef CONFIG_CHLIST
                            {
                                static char note[24];
                                if(state.bank_enabled)
                                    snprintf(note, sizeof(note), "Zone %s",
                                             chlist_zoneName(state.bank));
                                else
                                    snprintf(note, sizeof(note), "No zone");
#ifndef CONFIG_MEMZONE /* Always shown there */
                                _ui_keyNote(note);
#endif
                            }
#endif
                        }
                    }
                    if(state.ui_screen == MENU_CHANNEL
                       && ui_state.channel_mode == 0)
                    {
                        // A mode picked: its channels
                        int mode = _ui_channelModeAt(ui_state.menu_selected);
                        if(mode >= 0)
                        {
                            ui_state.channel_mode = (uint8_t)mode + 1;
                            ui_state.menu_selected = 0;
                        }
                    }
                    else if(state.ui_screen == MENU_CHANNEL)
                    {
                        int idx = _ui_channelOfMode(ui_state.channel_mode - 1,
                                                    ui_state.menu_selected);
                        if(idx >= 0)
                        {
                            // If we were in VFO mode, save VFO channel
                            if(ui_state.last_main_state == MAIN_VFO)
                                _ui_keepVfo();
                            // Of all channels: idx is a place in the list
                            bool zone = state.bank_enabled;
                            state.bank_enabled = false;
                            // Switch to MEM screen
                            if(_ui_fsm_loadChannel(idx, sync_rtx) != -1)
                                state.ui_screen = MAIN_MEM;
                            else
                                state.bank_enabled = zone;
                        }
                    }
#if defined(CONFIG_CHLIST) && defined(CONFIG_DMR_TX)
                    if(state.ui_screen == MENU_CONTACTS)
                    {
                        // A contact picked: the talkgroup transmit calls in
                        // the mode in use
                        uint32_t tg;
                        const char *name;
                        uint8_t mode = state.channel.mode;
                        if(_ui_contactAt(mode, ui_state.menu_selected, &tg,
                                         &name))
                        {
                            switch(mode)
                            {
#ifdef CONFIG_NXDN_TX
                                case OPMODE_NXDN:
                                    state.settings.nxdnTxTg = (uint16_t)tg;
                                    break;
#endif
#ifdef CONFIG_P25_TX
                                case OPMODE_P25:
                                    state.settings.p25TxTg = (uint16_t)tg;
                                    break;
#endif
                                default:
                                    state.settings.dmrTxTg = tg;
                                    break;
                            }
                            *sync_rtx = true;
                            _ui_menuBack(ui_state.last_main_state);
                        }
                    }
#endif
                }
                else if(msg.keys & KEY_ESC)
                {
                    // From a mode's channels back to the modes
                    if(state.ui_screen == MENU_CHANNEL
                       && ui_state.channel_mode != 0)
                    {
                        ui_state.menu_selected = (uint8_t)
                            _ui_channelModeIndex(ui_state.channel_mode - 1);
                        ui_state.channel_mode = 0;
                    }
                    else if(state.ui_screen == MENU_BANK && zonesFromKey)
                    {
                        zonesFromKey = false;
                        state.ui_screen = ui_state.last_main_state;
                    }
                    else
                        _ui_menuBack(MENU_TOP);
                }
                break;
#ifdef CONFIG_GPS
            // GPS menu screen
            case MENU_GPS:
                if ((msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
                {// quick press repeat vp, long press summary.
                    if (msg.long_press)
                        vp_announceGPSInfo(vpGPSAll);
                    else
                        vp_replayLastPrompt();
                    f1Handled = true;
                }
#ifdef CONFIG_UI_TALL
                /* Green turns it on and off */
                else if((msg.keys & KEY_ENTER) && !msg.long_press)
                    state.settings.gps_enabled = !state.settings.gps_enabled;
#endif
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
#endif
            // Settings menu screen
            case MENU_SETTINGS:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_num);
                else if(msg.keys & KEY_ENTER)
                {

                    switch(_ui_settingsItemAt(ui_state.menu_selected,
                                              state.channel.mode))
                    {
                        case S_DISPLAY:
                            state.ui_screen = SETTINGS_DISPLAY;
                            break;
#ifdef CONFIG_RTC
                        case S_TIMEDATE:
                            state.ui_screen = SETTINGS_TIMEDATE;
                            break;
#endif
#ifdef CONFIG_GPS
                        case S_GPS:
                            state.ui_screen = SETTINGS_GPS;
                            break;
#endif
                        case S_RADIO:
                        case S_SOUND:
                        case S_KEYS:
                        case S_TRANSMIT:
#ifdef CONFIG_SCAN
                        case S_SCAN:
#endif
                        {
                            uint8_t it = _ui_settingsItemAt(
                                ui_state.menu_selected, state.channel.mode);
                            _ui_radioGroup = (it == S_RADIO) ? RG_GENERAL
                                           : (it == S_SOUND) ? RG_SOUND
                                           : (it == S_KEYS) ? RG_KEYS
                                           : (it == S_TRANSMIT) ? RG_TRANSMIT
#ifdef CONFIG_SCAN
                                           : RG_SCAN;
#else
                                           : RG_GENERAL;
#endif
                            state.ui_screen = SETTINGS_RADIO;
                            ui_state.picker = false;
                            break;
                        }
#ifdef CONFIG_M17
                        case S_M17:
                            state.ui_screen = SETTINGS_M17;
                            break;
#endif
                        case S_FM:
                            state.ui_screen = SETTINGS_FM;
                            break;

#ifdef CONFIG_TETRA
                        case S_TETRA:
                            state.ui_screen = SETTINGS_TETRA;
                            break;
#endif
#ifdef CONFIG_DMR_RX
                        case S_DMR:
                            state.ui_screen = SETTINGS_DMR;
                            break;
#endif
#ifdef CONFIG_NXDN_RX
                        case S_NXDN:
                            state.ui_screen = SETTINGS_NXDN;
                            break;
#endif
#ifdef CONFIG_P25_RX
                        case S_P25:
                            state.ui_screen = SETTINGS_P25;
                            break;
#endif
#ifdef CONFIG_DPMR
                        case S_DPMR:
                            state.ui_screen = SETTINGS_DPMR;
                            break;
#endif
                        case S_ACCESSIBILITY:
                            state.ui_screen = SETTINGS_ACCESSIBILITY;
                            break;
#ifdef CONFIG_EXTRA_RAM
                        case S_EXTRA_RAM:
                            state.ui_screen = SETTINGS_EXTRA_RAM;
                            ui_state.edit_mode = false;
                            ui_state.extra_failed = false;
                            break;
#endif
                        case S_RESET2DEFAULTS:
                            state.ui_screen = SETTINGS_RESET2DEFAULTS;
                            break;
                        default:
                            state.ui_screen = MENU_SETTINGS;
                    }
                    // Reset menu selection
                    ui_state.menu_selected = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            // Flash backup and restore menu screen
            case MENU_BACKUP_RESTORE:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_num);
                else if(msg.keys & KEY_ENTER)
                {

                    switch(ui_state.menu_selected)
                    {
                        case BR_BACKUP:
                            state.ui_screen = MENU_BACKUP;
                            break;
                        case BR_RESTORE:
                            state.ui_screen = MENU_RESTORE;
                            break;
                        default:
                            state.ui_screen = MENU_BACKUP_RESTORE;
                    }
                    // Reset menu selection
                    ui_state.menu_selected = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
#ifdef CONFIG_CHLIST_EDIT
            // Programming menu: the editors of the channel list
            case MENU_PROGRAM:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(programming_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(programming_num);
                else if(msg.keys & KEY_ENTER)
                    _ui_chlOpen(ui_state.menu_selected);
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
#endif
#ifdef UI_TOOLS
            case MENU_TOOLS:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(TL_NUM);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(TL_NUM);
                else if(msg.keys & KEY_ENTER)
                    _ui_toolOpen(ui_state.menu_selected, sync_rtx);
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
#endif
            case MENU_BACKUP:
            case MENU_RESTORE:
                if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            // Info menu screen
            case MENU_INFO:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(info_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(info_num);
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            // About screen, scroll without rollover
            case MENU_ABOUT:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                {
                    if(ui_state.menu_selected > 0)
                        ui_state.menu_selected -= 1;
                }
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    ui_state.menu_selected += 1;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
#ifdef CONFIG_RTC
            // Time&Date settings screen
            case SETTINGS_TIMEDATE:
                if(msg.keys & KEY_ENTER)
                {
                    // Switch to set Time&Date mode
                    state.ui_screen = SETTINGS_TIMEDATE_SET;
                    // Reset input position and selection
                    ui_state.input_position = 0;
                    memset(&ui_state.new_timedate, 0, sizeof(datetime_t));
                    vp_announceBuffer(&currentLanguage->timeAndDate,
                                      true, false, "dd/mm/yy");
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
            // Time&Date settings screen, edit mode
            case SETTINGS_TIMEDATE_SET:
                if(msg.keys & KEY_ENTER)
                {
                    // Save time only if all digits have been inserted
                    if(ui_state.input_position < TIMEDATE_DIGITS)
                        break;
                    // Return to Time&Date menu, saving values
                    // NOTE: The user inserted a local time, we must save an UTC time
                    datetime_t utc_time = localTimeToUtc(ui_state.new_timedate,
                                                         state.settings.utc_timezone);
                    platform_setTime(utc_time);
                    state.time = utc_time;
                    vp_announceSettingsTimeDate();
                    state.ui_screen = SETTINGS_TIMEDATE;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(SETTINGS_TIMEDATE);
                else if(input_isNumberPressed(msg))
                {
                    // Discard excess digits
                    if(ui_state.input_position > TIMEDATE_DIGITS)
                        break;
                    ui_state.input_position += 1;
                    ui_state.input_number = input_getPressedNumber(msg);
                    _ui_timedate_add_digit(&ui_state.new_timedate, ui_state.input_position,
                                            ui_state.input_number);
                }
                break;
#endif
            case SETTINGS_DISPLAY:
                if(msg.keys & KEY_LEFT || (ui_state.edit_mode &&
                   (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)))
                {
                    switch(ui_state.menu_selected)
                    {
#ifdef CONFIG_SCREEN_BRIGHTNESS
                        case D_BRIGHTNESS:
                            _ui_changeBrightness(-5);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.brightness);
                            break;
#endif
#ifdef CONFIG_SCREEN_CONTRAST
                        case D_CONTRAST:
                            _ui_changeContrast(-4);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.contrast);
                            break;
#endif
                        case D_TIMER:
                            _ui_changeTimer(-1);
                            vp_announceDisplayTimer();
                            break;
                        case D_DIM_TIMER:
                            _ui_changeDimTimer(-1);
                            break;
                        case D_DIM_LEVEL:
                            _ui_changeDimLevel(-1);
                            break;
                        case D_BATTERY:
                            state.settings.batteryStyle =
                                (state.settings.batteryStyle + 3) % 4;
                            break;
                        case D_KEYPAD:
                            state.settings.keypadLight =
                                (state.settings.keypadLight + 2) % 3;
                            display_setBacklightLevel(
                                state.settings.brightness);
                            break;
#ifdef CONFIG_UI_TALL
                        case D_KEY_GUIDE:
                            state.settings.keyGuideOff ^= 1;
                            break;
                        case D_GUIDE_ROWS:
                            state.settings.keyGuideOne ^= 1;
                            break;
#endif
                        default:
                            state.ui_screen = SETTINGS_DISPLAY;
                    }
                }
                else if(msg.keys & KEY_RIGHT || (ui_state.edit_mode &&
                        (msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)))
                {
                    switch(ui_state.menu_selected)
                    {
#ifdef CONFIG_SCREEN_BRIGHTNESS
                        case D_BRIGHTNESS:
                            _ui_changeBrightness(+5);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.brightness);
                            break;
#endif
#ifdef CONFIG_SCREEN_CONTRAST
                        case D_CONTRAST:
                            _ui_changeContrast(+4);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.contrast);
                            break;
#endif
                        case D_TIMER:
                            _ui_changeTimer(+1);
                            vp_announceDisplayTimer();
                            break;
                        case D_DIM_TIMER:
                            _ui_changeDimTimer(+1);
                            break;
                        case D_DIM_LEVEL:
                            _ui_changeDimLevel(+1);
                            break;
                        case D_BATTERY:
                            state.settings.batteryStyle =
                                (state.settings.batteryStyle + 1) % 4;
                            break;
                        case D_KEYPAD:
                            state.settings.keypadLight =
                                (state.settings.keypadLight + 1) % 3;
                            display_setBacklightLevel(
                                state.settings.brightness);
                            break;
#ifdef CONFIG_UI_TALL
                        case D_KEY_GUIDE:
                            state.settings.keyGuideOff ^= 1;
                            break;
                        case D_GUIDE_ROWS:
                            state.settings.keyGuideOne ^= 1;
                            break;
#endif
                        default:
                            state.ui_screen = SETTINGS_DISPLAY;
                    }
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(display_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(display_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#ifdef CONFIG_GPS
            case SETTINGS_GPS:
                if(msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                   (ui_state.edit_mode &&
                   (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT ||
                    msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)))
                {
                    switch(ui_state.menu_selected)
                    {
                        case G_ENABLED:
                            if(state.settings.gps_enabled)
                                state.settings.gps_enabled = 0;
                            else
                                state.settings.gps_enabled = 1;
                            vp_announceSettingsOnOffToggle(&currentLanguage->gpsEnabled,
                                                           queueFlags,
                                                           state.settings.gps_enabled);
                            break;
#ifdef CONFIG_RTC
                        case G_SET_TIME:
                            state.settings.gpsSetTime = !state.settings.gpsSetTime;
                            vp_announceSettingsOnOffToggle(&currentLanguage->gpsSetTime,
                                                           queueFlags,
                                                           state.settings.gpsSetTime);
                            break;
                        case G_TIMEZONE:
                            if(msg.keys & KEY_LEFT || msg.keys & KEY_DOWN ||
                               msg.keys & KNOB_LEFT)
                                state.settings.utc_timezone -= 1;
                            else if(msg.keys & KEY_RIGHT || msg.keys & KEY_UP ||
                                    msg.keys & KNOB_RIGHT)
                                state.settings.utc_timezone += 1;
                            vp_announceTimeZone(state.settings.utc_timezone, queueFlags);
                            break;
#endif
                        default:
                            state.ui_screen = SETTINGS_GPS;
                    }
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_gps_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_gps_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#endif
            // Radio and Repeater settings
            case SETTINGS_RADIO:
            case SETTINGS_REPEATER:
            {
                uint8_t item = _ui_radioItemAt(state.ui_screen,
                                               ui_state.menu_selected);
                // A setting's choices, open as a list: Up / Down to one
                // (heard, for a sound), Enter to take it, Red to leave
                if (ui_state.picker)
                {
                    uint8_t n = _ui_radioChoices(item);
                    if (n == 0)
                        ui_state.picker = false;
                    else if (msg.keys & (KEY_UP | KNOB_LEFT | KEY_DOWN
                                         | KNOB_RIGHT))
                    {
                        bool up = msg.keys & (KEY_UP | KNOB_LEFT);
                        ui_state.picker_sel = (uint8_t)
                            ((ui_state.picker_sel + (up ? n - 1 : 1)) % n);
                        _ui_radioPreview(item, ui_state.picker_sel);
                    }
                    else if (msg.keys & KEY_ENTER)
                    {
                        _ui_radioChoiceSet(item, ui_state.picker_sel);
                        ui_state.picker = false;
                        // Offset's last choice: a shift of your own, typed
                        if (item == R_OFFSET
                            && ui_state.picker_sel >= n_offset_presets)
                        {
                            ui_state.edit_mode = true;
                            ui_state.new_offset = 0;
                        }
                    }
                    else if (msg.keys & KEY_ESC)
                        ui_state.picker = false;
                    break;
                }
                // If the entry is selected with enter we are in edit_mode
                if (ui_state.edit_mode)
                {
                    switch(item)
                    {
                        case R_OFFSET:
                            // Handle offset frequency input
#if defined(CONFIG_UI_NO_KEYBOARD)
                            if(msg.long_press && msg.keys & KEY_ENTER)
                            {
                                // Long press on CONFIG_UI_NO_KEYBOARD causes digits to advance by one
                                ui_state.new_offset /= 10;
#else
                            if(msg.keys & KEY_ENTER)
                            {
#endif
                                // Apply new offset if it is within the hardware
                                // limits of the radio
                                // On the side Direction has it
                                freq_t rx = state.channel.rx_frequency;
                                freq_t off = ui_state.new_offset;
                                bool below = state.channel.tx_frequency < rx;
                                freq_t new_freq = below ? (rx - off)
                                                        : (rx + off);
                                if (!(below && off > rx)
                                    && _ui_freq_check_limits(new_freq))
                                {
                                    state.channel.tx_frequency = new_freq;
                                    vp_queueStringTableEntry(&currentLanguage->offset);
                                    vp_queueFrequency(ui_state.new_offset);
                                    ui_state.edit_mode = false;
                                }
                            }
                            else
                            if(msg.keys & KEY_ESC)
                            {
                                // Announce old frequency offset
                                vp_queueStringTableEntry(&currentLanguage->offset);
                                vp_queueFrequency((int32_t)state.channel.tx_frequency - (int32_t)state.channel.rx_frequency);
                            }
                            else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                    msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            {
                                _ui_numberInputDel(&ui_state.new_offset);
                            }
#if defined(CONFIG_UI_NO_KEYBOARD)
                            else if(msg.keys & KNOB_LEFT || msg.keys & KNOB_RIGHT || msg.keys & KEY_ENTER)
#else
                            else if(input_isNumberPressed(msg))
#endif
                            {
                                _ui_numberInputKeypad(&ui_state.new_offset, msg);
                                ui_state.input_position += 1;
                            }
                            else if (msg.long_press && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
                            {
                                vp_queueFrequency(ui_state.new_offset);
                                f1Handled=true;
                            }
                            break;
                        case R_CALLSIGN:
                            // Text input for the callsign
                            if(msg.keys & KEY_ENTER)
                            {
                                _ui_textInputConfirm(ui_state.new_callsign);
                                // Save selected callsign and disable input mode
                                strncpy(state.settings.callsign, ui_state.new_callsign, 10);
                                ui_state.edit_mode = false;
                                vp_announceBuffer(&currentLanguage->callsign,
                                                  false, true, state.settings.callsign);
                            }
                            else if(msg.keys & KEY_ESC)
                            {
                                // Discard selected callsign and disable input mode
                                ui_state.edit_mode = false;
                                vp_announceBuffer(&currentLanguage->callsign,
                                                  false, true, state.settings.callsign);
                            }
                            else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                     msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            {
                                _ui_textInputDel(ui_state.new_callsign);
                            }
                            else if(input_isCharPressed(msg))
                            {
                                _ui_textInputKeypad(ui_state.new_callsign, 9, msg, true);
                            }
                            else if (msg.long_press && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
                            {
                                vp_announceBuffer(&currentLanguage->callsign,
                                                  true, true, ui_state.new_callsign);
                                f1Handled=true;
                            }
                            break;
                        case R_BOOT_MSG:
                            // Text input for the line under the splash
                            if(msg.keys & KEY_ENTER)
                            {
                                _ui_textInputConfirm(ui_state.new_meta_text);
                                strncpy(state.settings.bootMsg,
                                        ui_state.new_meta_text,
                                        sizeof(state.settings.bootMsg) - 1);
                                state.settings.bootMsg[
                                    sizeof(state.settings.bootMsg) - 1] = '\0';
                                ui_state.edit_mode = false;
                            }
                            else if(msg.keys & KEY_ESC)
                                ui_state.edit_mode = false;
                            else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                    msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                                _ui_textInputDel(ui_state.new_meta_text);
                            else if(input_isCharPressed(msg))
                                _ui_textInputKeypad(ui_state.new_meta_text,
                                                    sizeof(state.settings.bootMsg)
                                                        - 1,
                                                    msg, false);
                            break;
#ifdef CONFIG_DV_TX
                        case R_DSTAR_RPT:
                        case R_DSTAR_UR:
                        {
                            // A callsign, and a module letter after a space;
                            // nothing typed: direct, or CQCQCQ
                            char *to = (item == R_DSTAR_RPT)
                                     ? state.settings.dstarRpt
                                     : state.settings.dstarUr;
                            if(msg.keys & KEY_ENTER)
                            {
                                _ui_textInputConfirm(ui_state.new_meta_text);
                                strncpy(to, ui_state.new_meta_text,
                                        sizeof(state.settings.dstarRpt));
                            }
                            else if(msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT
                                                | KEY_RIGHT))
                                _ui_textInputDel(ui_state.new_meta_text);
                            else if(input_isCharPressed(msg))
                                _ui_textInputKeypad(ui_state.new_meta_text,
                                                    sizeof(state.settings.dstarRpt),
                                                    msg, true);
                            break;
                        }
#endif
                        case R_DIRECTION:
                            if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                               msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                               msg.keys & KNOB_LEFT || msg.keys & KNOB_RIGHT)
                            {
                                // Invert frequency offset direction
                                if (state.channel.tx_frequency >= state.channel.rx_frequency)
                                    state.channel.tx_frequency -= 2 * ((int32_t)state.channel.tx_frequency - (int32_t)state.channel.rx_frequency);
                                else // Switch to positive offset
                                    state.channel.tx_frequency -= 2 * ((int32_t)state.channel.tx_frequency - (int32_t)state.channel.rx_frequency);
                            }
                            break;
                        case R_STEP:
                            if (msg.keys & KEY_UP || msg.keys & KEY_RIGHT || msg.keys & KNOB_RIGHT)
                            {
                                // Cycle over the available frequency steps
                                state.step_index++;
                                state.step_index %= n_freq_steps;
                            }
                            else if(msg.keys & KEY_DOWN || msg.keys & KEY_LEFT || msg.keys & KNOB_LEFT)
                            {
                                state.step_index += n_freq_steps;
                                state.step_index--;
                                state.step_index %= n_freq_steps;
                            }
                            break;
                        default:
                            if(msg.keys & (KEY_UP | KEY_DOWN | KEY_LEFT |
                                           KEY_RIGHT | KNOB_LEFT | KNOB_RIGHT))
                            {
                                int step = (msg.keys & (KEY_UP | KEY_RIGHT |
                                                        KNOB_RIGHT)) ? 1 : -1;
                                _ui_changeRadioSetting(item, step);
                            }
                    }
                    // If ENTER or ESC are pressed, exit edit mode, R_OFFSET is managed separately
                    if((item != R_OFFSET && msg.keys & KEY_ENTER) || msg.keys & KEY_ESC)
                        ui_state.edit_mode = false;
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(_ui_radioRows(state.ui_screen));
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(_ui_radioRows(state.ui_screen));
                else if((msg.keys & KEY_ENTER) && (item == R_KEY_MAP)) {
                    ui_state.picker_sel = 0;
                    state.ui_screen = SETTINGS_KEYMAP;
                }
#ifdef CONFIG_SCAN
                else if((msg.keys & KEY_ENTER) && (item == R_SCAN_SKIPPED)) {
                    scanSkip_clear();
                }
#endif
                else if((msg.keys & KEY_ENTER) && (_ui_radioChoices(item) > 0)) {
                    ui_state.picker = true;
                    ui_state.picker_sel = _ui_radioChoiceNow(item);
                }
                else if(msg.keys & KEY_ENTER) {
                    ui_state.edit_mode = true;
                    // If we are entering R_OFFSET clear temp offset
                    if (item == R_OFFSET)
                        ui_state.new_offset = 0;
                    if (_ui_radioItemIsText(item))
                        _ui_textInputReset(ui_state.new_meta_text,
                                           sizeof(ui_state.new_meta_text));
                    if (item == R_CALLSIGN)
                    {
                        _ui_textInputReset(ui_state.new_callsign,
                                           sizeof(ui_state.new_callsign));
                        vp_announceBuffer(&currentLanguage->callsign,
                                          true, true, ui_state.new_callsign);
                    }
                    // Reset input position
                    ui_state.input_position = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
            }
            // Custom Keys > Key map: Up / Down scroll, Red back
            case SETTINGS_KEYMAP:
                if(msg.keys & (KEY_UP | KNOB_LEFT))
                {
                    if(ui_state.picker_sel > 0)
                        ui_state.picker_sel--;
                }
                else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
                {
                    if(ui_state.picker_sel + 1 < _ui_keyMapLines())
                        ui_state.picker_sel++;
                }
                else if(msg.keys & (KEY_ESC | KEY_ENTER))
                    state.ui_screen = SETTINGS_RADIO;
                break;
#ifdef CONFIG_M17
            // M17 Settings
            case SETTINGS_M17:
                if(ui_state.edit_mode)
                {
                    switch (ui_state.menu_selected)
                    {
                        case M17_METATEXT:
                            // Handle text input for the M17 meta text
                            if(msg.keys & KEY_ENTER)
                            {
                                _ui_textInputConfirm(ui_state.new_meta_text);
                                // Save selected message and disable input mode
                                strncpy(state.settings.M17_meta_text, ui_state.new_meta_text, 52);
                                ui_state.edit_meta_text = false;
                                ui_state.edit_mode = false;
                                vp_announceBuffer(&currentLanguage->metaText,
                                                  false, true, state.settings.M17_meta_text);
                            }
                            else if(msg.keys & KEY_ESC)
                            {
                                // Discard selected message and disable input mode
                                ui_state.edit_meta_text = false;
                                ui_state.edit_mode = false;
                                vp_announceBuffer(&currentLanguage->metaText,
                                                  false, true, state.settings.M17_meta_text);
                            }
                            else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                     msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            {
                                _ui_textInputDel(ui_state.new_meta_text);
                            }
                            else if(input_isCharPressed(msg))
                            {
                                _ui_textInputKeypad(ui_state.new_meta_text, 52, msg, false);
                            }
                            else if (msg.long_press && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
                            {
                                vp_announceBuffer(&currentLanguage->metaText,
                                                  true, true, ui_state.new_meta_text);
                                f1Handled=true;
                            }
                            break;
                        case M17_CAN:
                            if(msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                                _ui_changeM17Can(-1);
                            else if(msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                                _ui_changeM17Can(+1);
                            else if(msg.keys & KEY_ENTER)
                                ui_state.edit_mode = !ui_state.edit_mode;
                            else if(msg.keys & KEY_ESC)
                                ui_state.edit_mode = false;
                            break;
                        case M17_CAN_RX:
                            if(msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                                (ui_state.edit_mode &&
                                 (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT ||
                                  msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)))
                            {
                                state.settings.m17_can_rx =
                                    !state.settings.m17_can_rx;
                            }
                            else if(msg.keys & KEY_ENTER)
                                ui_state.edit_mode = !ui_state.edit_mode;
                            else if(msg.keys & KEY_ESC)
                                ui_state.edit_mode = false;
                            break;
#ifdef CONFIG_TETRA_CALLREC
                        case M17_SAVE_CALLS:
                            if(msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT ||
                                (ui_state.edit_mode &&
                                 (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT ||
                                  msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)))
                                _ui_toggleSaveMode(OPMODE_M17);
                            else if(msg.keys & KEY_ENTER)
                                ui_state.edit_mode = !ui_state.edit_mode;
                            else if(msg.keys & KEY_ESC)
                                ui_state.edit_mode = false;
#endif
                    }
                }
                else
                {
                    if(msg.keys & KEY_ENTER)
                    {
                        // Enable edit mode
                        ui_state.edit_mode = true;

                        // If message input, reset text input variables
                        if(ui_state.menu_selected == M17_METATEXT)
                        {
                            //   ui_state.edit_mode = false;
                            ui_state.edit_meta_text = true;
                            _ui_textInputReset(ui_state.new_meta_text,
                                    sizeof(ui_state.new_meta_text));
                            vp_announceBuffer(&currentLanguage->metaText,
                                            true, true, ui_state.new_meta_text);
                        }
                    }
                    else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                        _ui_menuUp(settings_m17_num);
                    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                        _ui_menuDown(settings_m17_num);
                    else if((msg.keys & KEY_RIGHT) && (ui_state.menu_selected == M17_CAN))
                            _ui_changeM17Can(+1);
                    else if((msg.keys & KEY_LEFT)  && (ui_state.menu_selected == M17_CAN))
                            _ui_changeM17Can(-1);
                    else if(msg.keys & KEY_ESC)
                    {
                        *sync_rtx = true;
                        _ui_menuBack(MENU_SETTINGS);
                    }
                }
                break;
#endif
#ifdef CONFIG_MEMCH_MENU
            // Memory: choose a slot, then save, rename or delete
            case SETTINGS_MEMORY:
                _ui_memoryKeys(msg, sync_rtx);
                break;
#ifdef CONFIG_MEMZONE
            case SETTINGS_ZONES:
                _ui_zonesKeys(msg, sync_rtx);
                break;
#endif
#endif
#ifdef CONFIG_CHLIST_EDIT
            // The channel list edited on the radio
            case SETTINGS_CHLIST:
                _ui_chlKeys(msg);
                break;
#endif
            // FM settings: Enter, then Up / Down change the value
            case SETTINGS_FM:
                if(ui_state.edit_mode &&
                   (msg.keys & (KEY_UP | KEY_DOWN | KNOB_LEFT | KNOB_RIGHT |
                                KEY_LEFT | KEY_RIGHT)))
                {
                    int step = (msg.keys & (KEY_UP | KNOB_RIGHT | KEY_RIGHT))
                             ? 1 : -1;
                    _ui_changeFmSetting(ui_state.menu_selected, step);
                    *sync_rtx = true;
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_fm_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_fm_num);
                else if((msg.keys & KEY_ENTER) && !ui_state.edit_mode
                        && ((ui_state.menu_selected == FM_TX_TONE)
                            || (ui_state.menu_selected == FM_RX_TONE)))
                    _ui_tonePickOpen(ui_state.menu_selected == FM_TX_TONE);
                #ifdef CONFIG_FAST_COPY
                else if((msg.keys & KEY_ENTER)
                        && (ui_state.menu_selected == FM_TONE_SCAN))
                    _ui_toneScanOpen();
                #endif
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                {
                    if(ui_state.edit_mode)
                        ui_state.edit_mode = false;
                    else
                        _ui_menuBack(MENU_SETTINGS);
                }
                break;

            case TONE_PICK:
                _ui_tonePickKey(msg, sync_rtx);
                break;

            #ifdef CONFIG_FAST_COPY
            case TONE_SCAN:
                _ui_toneScanKey(msg, sync_rtx);
                break;
            #endif

            #ifdef CONFIG_BCAST_FM
            case BCAST_FM:
                _ui_bcastKey(msg);
                break;
            #endif
            #ifdef CONFIG_WEATHER
            case WEATHER:
                _ui_weatherKey(msg);
                break;
            #ifdef CONFIG_FM_DATA
            case APRS_LIST:
            case APRS_DETAIL:
                _ui_aprsKey(msg);
                break;
            case PAGER_LIST:
            case PAGER_DETAIL:
                _ui_pagerKey(msg);
                break;
#ifdef CONFIG_ACARS
            case ACARS_LIST:
            case ACARS_DETAIL:
                _ui_aircraftKey(msg);
                break;
#endif
#ifdef CONFIG_FM_SSTV
            case PICTURES:
                _ui_picturesKey(msg);
                break;
#ifdef CONFIG_SAVED_PICTURES
            case PICTURES_SAVED:
            case PICTURE_VIEW:
                _ui_savedPicturesKey(msg);
                break;
#endif
#ifdef CONFIG_SSTV_TX
            case PICTURE_SEND:
                _ui_sendPictureKey(msg);
                break;
#endif
#endif
            #endif
            #endif
#ifdef CONFIG_NEARBY
            case NEARBY:
            {
                int pick = nearby_key(msg);
                if(pick == PLACES_BACK)
                    _ui_menuBack(MENU_TOOLS);
                else if(pick >= 0)
                    _ui_goToChannel((uint16_t)pick, sync_rtx);
                break;
            }
#endif
#ifdef CONFIG_SATELLITES
            case SATELLITES:
            case SATELLITE_VIEW:
                if(sats_key(msg) == PLACES_BACK)
                    state.ui_screen = ui_state.last_main_state;
                break;
#endif

            #ifdef CONFIG_TETRA
            // Messages: up / down select, green opens one, red goes back
            case TETRA_MESSAGES:
            case TETRA_MESSAGE:
            {
                uint8_t count = tetraStatus_messageCount();
                if(msg.long_press || msg.keys == 0)
                    break;
                if(msg.keys & (KEY_UP | KNOB_LEFT))
                {
                    if(ui_state.msg_sel > 0)
                        ui_state.msg_sel--;
                }
                else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
                {
                    if(ui_state.msg_sel + 1 < count)
                        ui_state.msg_sel++;
                }
                else if((msg.keys & KEY_ENTER) && count > 0
                        && state.ui_screen == TETRA_MESSAGES)
                    state.ui_screen = TETRA_MESSAGE;
                else if(msg.keys & KEY_ESC)
                {
                    if(state.ui_screen == TETRA_MESSAGE)
                        state.ui_screen = TETRA_MESSAGES;
                    else
                        _ui_menuBack(MENU_TOP);
                }
                break;
            }

            // Activity: up / down select, green shows one, red goes back
            case TETRA_ACTIVITY:
            case TETRA_ACTIVITY_DETAIL:
            {
                uint8_t count = tetraStatus_activityCount();
                if(msg.long_press || msg.keys == 0)
                    break;
                if(msg.keys & (KEY_UP | KNOB_LEFT))
                {
                    if(ui_state.activity_sel > 0)
                        ui_state.activity_sel--;
                }
                else if(msg.keys & (KEY_DOWN | KNOB_RIGHT))
                {
                    if(ui_state.activity_sel + 1 < count)
                        ui_state.activity_sel++;
                }
                else if((msg.keys & KEY_ENTER) && count > 0
                        && state.ui_screen == TETRA_ACTIVITY)
                    state.ui_screen = TETRA_ACTIVITY_DETAIL;
                else if(msg.keys & KEY_ESC)
                {
                    if(state.ui_screen == TETRA_ACTIVITY_DETAIL)
                        state.ui_screen = TETRA_ACTIVITY;
                    else
                        _ui_menuBack(MENU_TOP);
                }
                break;
            }
            #endif

            case SETTINGS_ACCESSIBILITY:
                if(msg.keys & KEY_LEFT || (ui_state.edit_mode &&
                   (msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)))
                {
                    switch(ui_state.menu_selected)
                    {
                        case A_MACRO_LATCH:
                            _ui_changeMacroLatch(false);
                            break;
                        case A_LEVEL:
                            _ui_changeVoiceLevel(-1);
                            break;
                        case A_PHONETIC:
                            _ui_changePhoneticSpell(false);
                            break;
                        default:
                            state.ui_screen = SETTINGS_ACCESSIBILITY;
                    }
                }
                else if(msg.keys & KEY_RIGHT || (ui_state.edit_mode &&
                        (msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)))
                {
                    switch(ui_state.menu_selected)
                    {
                        case A_MACRO_LATCH:
                            _ui_changeMacroLatch(true);
                            break;
                        case A_LEVEL:
                            _ui_changeVoiceLevel(1);
                            break;
                        case A_PHONETIC:
                            _ui_changePhoneticSpell(true);
                            break;
                        default:
                            state.ui_screen = SETTINGS_ACCESSIBILITY;
                    }
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_accessibility_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_accessibility_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#ifdef CONFIG_TETRA
            // TETRA settings: Enter, then Up / Down switch on and off
            case SETTINGS_TETRA:
                if(ui_state.edit_mode &&
                   (msg.keys & (KEY_UP | KEY_DOWN | KNOB_LEFT | KNOB_RIGHT |
                                KEY_LEFT | KEY_RIGHT)))
                {
                    bool on = (msg.keys & (KEY_UP | KNOB_RIGHT | KEY_RIGHT)) != 0;
                    _ui_changeTetraSetting(ui_state.menu_selected, on);
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_tetra_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_tetra_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#endif
#ifdef CONFIG_DMR_RX
            // DMR settings: Enter, then Up / Down change the value
            case SETTINGS_DMR:
                if(ui_state.edit_mode &&
                   (msg.keys & (KEY_UP | KEY_DOWN | KNOB_LEFT | KNOB_RIGHT |
                                KEY_LEFT | KEY_RIGHT)))
                {
                    int step = (msg.keys & (KEY_UP | KNOB_RIGHT | KEY_RIGHT))
                             ? 1 : -1;
                    _ui_changeDmrSetting(ui_state.menu_selected, step);
                    *sync_rtx = true;
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_dmr_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_dmr_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#endif
#ifdef CONFIG_NXDN_RX
            // NXDN settings: Enter, then Up / Down change the value
            case SETTINGS_NXDN:
                if(ui_state.edit_mode &&
                   (msg.keys & (KEY_UP | KEY_DOWN | KNOB_LEFT | KNOB_RIGHT |
                                KEY_LEFT | KEY_RIGHT)))
                {
                    int step = (msg.keys & (KEY_UP | KNOB_RIGHT | KEY_RIGHT))
                             ? 1 : -1;
                    _ui_changeNxdnSetting(ui_state.menu_selected, step);
                    *sync_rtx = true;
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_nxdn_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_nxdn_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#endif
#ifdef CONFIG_DPMR
            // dPMR settings: Enter, then Up / Down change the value
            case SETTINGS_DPMR:
                if(ui_state.edit_mode &&
                   (msg.keys & (KEY_UP | KEY_DOWN | KNOB_LEFT | KNOB_RIGHT |
                                KEY_LEFT | KEY_RIGHT)))
                {
                    int step = (msg.keys & (KEY_UP | KNOB_RIGHT | KEY_RIGHT))
                             ? 1 : -1;
                    _ui_changeDpmrSetting(ui_state.menu_selected, step);
                    *sync_rtx = true;
                }
#ifdef CONFIG_DPMR_TX
                // * makes the ID called a talkgroup's, one more * each time
                else if((msg.keys & KEY_STAR) && !msg.long_press
                        && (ui_state.menu_selected == DPMR_TX_TO))
                    state.settings.dpmrTxTo = dpmrTx_nextKind(
                        dpmrTx_called(state.settings.dpmrTxTo));
#endif
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_dpmr_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_dpmr_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#endif
#ifdef CONFIG_P25_RX
            // P25 settings: Enter, then Up / Down change the value
            case SETTINGS_P25:
                if(ui_state.edit_mode &&
                   (msg.keys & (KEY_UP | KEY_DOWN | KNOB_LEFT | KNOB_RIGHT |
                                KEY_LEFT | KEY_RIGHT)))
                {
                    int step = (msg.keys & (KEY_UP | KNOB_RIGHT | KEY_RIGHT))
                             ? 1 : -1;
                    _ui_changeP25Setting(ui_state.menu_selected, step);
                    *sync_rtx = true;
                }
                else if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_p25_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_p25_num);
                else if(msg.keys & KEY_ENTER)
                    ui_state.edit_mode = !ui_state.edit_mode;
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#endif
#ifdef CONFIG_EXTRA_RAM
            case SETTINGS_EXTRA_RAM:
                _ui_extraRamKey(msg);
                break;
#endif
            case SETTINGS_RESET2DEFAULTS:
                if(! ui_state.edit_mode){
                    //require a confirmation ENTER, then another
                    //edit_mode is slightly misused to allow for this
                    if(msg.keys & KEY_ENTER)
                    {
                        ui_state.edit_mode = true;
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        _ui_menuBack(MENU_SETTINGS);
                    }
                } else {
                    if(msg.keys & KEY_ENTER)
                    {
                        ui_state.edit_mode = false;
                        state_resetSettingsAndVfo();
#ifdef CONFIG_TETRA
                        _ui_tetraApplySettings();
#endif
#ifdef CONFIG_DMR_RX
                        _ui_dmrApplySettings();
#endif
                        _ui_menuBack(MENU_SETTINGS);
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        ui_state.edit_mode = false;
                        _ui_menuBack(MENU_SETTINGS);
                    }
                }
                break;
        }

        // Enable Tx only if in MAIN_VFO or MAIN_MEM states
        bool inMemOrVfo = (state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM);
        #ifdef CONFIG_BCAST_FM
        // The FM channel stays in use behind the broadcast radio
        inMemOrVfo = inMemOrVfo || (state.ui_screen == BCAST_FM);
        #endif
        #ifdef CONFIG_SSTV_TX
        // A picture is sent from its own screen
        inMemOrVfo = inMemOrVfo || (state.ui_screen == PICTURE_SEND);
        #endif
        if ((macro_menu == true) || ((inMemOrVfo == false) && (state.txDisable == false)))
        {
            state.txDisable = true;
            *sync_rtx = true;
        }
        // Opening a menu or settings page: on the item it was left on
        if((priorUIScreen != state.ui_screen) && !ui_state.edit_mode
           && _ui_remembersPlace(state.ui_screen))
        {
            if(state.ui_screen == SETTINGS_RADIO)
                ui_state.menu_selected =
                    menuSelOfGroup[_ui_radioGroup % RG_COUNT];
            else
                ui_state.menu_selected = menuSelOfScreen[state.ui_screen];
        }
        if (!f1Handled && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
        {
            vp_replayLastPrompt();
        }
        else if ((priorUIScreen!=state.ui_screen) && state.settings.vpLevel > vpLow)
        {
            // When we switch to VFO or Channel screen, we need to announce it.
            // Likewise for information screens.
            // All other cases are handled as needed.
            vp_announceScreen(state.ui_screen);
        }
        // generic beep for any keydown if beep is enabled.
        // At vp levels higher than beep, keys will generate voice so no need
        // to beep or you'll get an unwanted click.
        if ((msg.keys &0xffff) && (state.settings.vpLevel == vpBeep
                                   || state.settings.keyBeep))
            vp_alert(BEEP_KEY_GENERIC, SHORT_BEEP);
        // If we exit and re-enter the same menu, we want to ensure it speaks.
        if (msg.keys & KEY_ESC)
            _ui_reset_menu_anouncement_tracking();
    }
    else if(event.type == EVENT_STATUS)
    {
        _ui_txTimeoutTick(now, txOngoing, sync_rtx);
#if defined(CONFIG_NEARBY) || defined(CONFIG_SATELLITES)
        places_track();
#endif
        _ui_txBusyTick(txOngoing);
#if defined(CONFIG_CHLIST) && !defined(CONFIG_MEMZONE)
        /* A zone hold let go, its release event taken by another key's
         * handler: up and down work again */
        if (zoneKeyLatched && !(kbd_getKeys() & (KEY_UP | KEY_DOWN))) {
            zoneKeyLatched = false;
            zoneReleasedAt = now;
        }
#endif
        if (tgHoldMode != 0 && state.channel.mode != tgHoldMode)
            _ui_tgHoldRelease();
        _ui_autoLockTick(now, txOngoing);
        _ui_lowBatTick(now, txOngoing);
#ifdef CONFIG_SCAN
        _ui_scanFoundTick(now);
        _ui_scanTick(now, sync_rtx);
#ifdef CONFIG_WEATHER
        _ui_weatherTick(now, sync_rtx);
#endif
        _ui_dualWatchTick(now, sync_rtx);
#if defined(CONFIG_SPECTRUM) && defined(CONFIG_UI_TALL)
        _ui_spectrumTick(sync_rtx);
#endif
#endif
#ifdef CONFIG_NXDN_RX
        _ui_nxdnStrongestTick(sync_rtx);
#endif
#ifdef CONFIG_FAST_COPY
        _ui_fastCopyTick(sync_rtx);
#endif
        // Channel number typed and left: jump to it
        if(ui_state.ch_entry_digits > 0)
        {
            if(state.ui_screen != MAIN_MEM
               && !(state.ui_screen == MAIN_VFO && state.dwSide != 0))
                _ui_chEntryCancel();
            else if(now - ui_state.ch_entry_tick >= CH_ENTRY_TIMEOUT_MS)
                _ui_chEntryConfirm(sync_rtx);
        }

#ifdef CONFIG_GPS
        if ((state.ui_screen == MENU_GPS) &&
            (!vp_isPlaying()) &&
            (state.settings.vpLevel > vpLow) &&
            (!txOngoing && !rtx_rxSquelchOpen()))
        {// automatically read speed and direction changes only!
            enum vpGPSInfoFlags whatChanged = GetGPSDirectionOrSpeedChanged();
            if (whatChanged != vpGPSNone)
                vp_announceGPSInfo(whatChanged);
        }
#endif //            CONFIG_GPS

        bool tetraCall = false;
        #ifdef CONFIG_TETRA
        // A TETRA call wakes the screen and keeps it on
        tetraCall = _ui_tetraCallActive();
        #endif
        #ifdef CONFIG_DMR_RX
        // So does a DMR call
        if(state.channel.mode == OPMODE_DMR)
        {
            struct dmrStatus ds;
            dmr_getStatus(&ds);
            for(int i = 0; i < 3; i++)
                tetraCall = tetraCall || ds.slot[i].active;
        }
        #endif
        #ifdef CONFIG_P25_RX
        if(state.channel.mode == OPMODE_P25)
        {
            struct p25Status ps;
            p25_getStatus(&ps);
            tetraCall = tetraCall || ps.current.active;
        }
        #endif
        #if defined(CONFIG_DSTAR) || defined(CONFIG_YSF)
        if((state.channel.mode == OPMODE_DSTAR)
           || (state.channel.mode == OPMODE_YSF))
        {
            struct dvStatus dv;
            dv_getStatus(&dv);
            tetraCall = tetraCall || dv.call.active;
        }
        #endif
        #ifdef CONFIG_DPMR
        if(state.channel.mode == OPMODE_DPMR)
        {
            struct dpmrStatus ps;
            dpmr_getStatus(&ps);
            tetraCall = tetraCall || ps.current.active;
        }
        #endif

        bool watching = false;
        #ifdef CONFIG_SPECTRUM
        // The spectrum view keeps the screen on
        watching = (state.ui_screen == SPECTRUM);
        #endif
        #ifdef CONFIG_FOX_HUNT
        watching = watching || (state.ui_screen == FOX_HUNT);
        #endif
        #ifdef CONFIG_FAST_COPY
        // So does a tone scan, until it has a result
        watching = watching || ui_state.tone_scan_on;
        #endif

        // VOX transmits without PTT
        if (rtx_getCurrentStatus().opStatus == TX)
            watching = true;

        if (txOngoing || rtx_rxSquelchOpen() ||
#ifdef CONFIG_SIDES
            rtx_secondOpen(NULL) ||
#endif
            tetraCall || watching ||
            (state.volume != last_state.volume))
        {
            _ui_exitStandby(now);
            return;
        }

        if (_ui_checkStandby(now - last_event_tick))
        {
            _ui_enterStandby();
        }
        else if (_ui_checkDim(now - last_event_tick))
        {
            _ui_enterDim();
        }
    }
}

bool ui_updateGUI()
{
    if(redraw_needed == false)
        return false;

    if(!layout_ready)
    {
        _ui_calculateLayout(&layout);
        layout_ready = true;
    }
    // Draw current GUI page
    switch(last_state.ui_screen)
    {
        // VFO main screen
        case MAIN_VFO:
            _ui_drawMainVFO(&ui_state);
            break;
        // VFO frequency input screen
        case MAIN_VFO_INPUT:
            _ui_drawMainVFOInput(&ui_state);
            break;
        // MEM main screen
        case MAIN_MEM:
            _ui_drawMainMEM(&ui_state);
            break;
        // Top menu screen
        case MENU_TOP:
            _ui_drawMenuTop(&ui_state);
            break;
        // Zone menu screen
        case MENU_BANK:
            _ui_drawMenuBank(&ui_state);
            break;
#ifdef CONFIG_SCAN
        // Before a VFO scan or a fast copy
        case RANGE_SETUP:
            _ui_drawRangeSetup(&ui_state);
            break;
        case SCAN_FOUND:
            _ui_drawScanFound(&ui_state);
            break;
#endif
        // Channel menu screen
        case MENU_CHANNEL:
            _ui_drawMenuChannel(&ui_state);
            break;
        // Contacts menu screen
        case MENU_CONTACTS:
            _ui_drawMenuContacts(&ui_state);
            break;
#ifdef CONFIG_GPS
        // GPS menu screen
        case MENU_GPS:
            _ui_drawMenuGPS();
            break;
#endif
#ifdef CONFIG_FOX_HUNT
        case FOX_HUNT:
            _ui_drawFox(&ui_state);
            break;
#endif
        // Settings menu screen
        case MENU_SETTINGS:
            _ui_drawMenuSettings(&ui_state);
            break;
#ifdef CONFIG_TETRA
        // TETRA recent calls
        case TETRA_RECENT:
            _ui_drawTetraRecent(&ui_state);
            break;
        case TETRA_RECENT_DETAIL:
            _ui_drawTetraRecentDetail(&ui_state);
            break;
        case TETRA_FIELD_TEST:
            _ui_drawTetraFieldTest(&ui_state);
            break;
        case TETRA_FINDER:
            _ui_drawTetraFinder(&ui_state);
            break;
        case TETRA_HUNT_VIEW:
            _ui_drawTetraHunt(&ui_state);
            break;
        case TETRA_HISTORY_VIEW:
            _ui_drawTetraHistory(&ui_state);
            break;
#endif
#ifdef UI_CALL_HISTORY
        case CALLS_MENU:
            _ui_drawCallsMenu(&ui_state);
            break;
#endif
#ifdef CONFIG_DMR_RX
        case DMR_RECENT:
            _ui_drawDmrRecent(&ui_state);
            break;
        case SETTINGS_DMR:
            _ui_drawSettingsDmr(&ui_state);
            break;
#endif
#ifdef CONFIG_NXDN_RX
        case SETTINGS_NXDN:
            _ui_drawSettingsNxdn(&ui_state);
            break;
#endif
#ifdef CONFIG_P25_RX
        case SETTINGS_P25:
            _ui_drawSettingsP25(&ui_state);
            break;
#endif
#ifdef CONFIG_DPMR
        case SETTINGS_DPMR:
            _ui_drawSettingsDpmr(&ui_state);
            break;
#endif
#ifdef CONFIG_FAST_COPY
        case FAST_COPY:
            _ui_drawFastCopy(&ui_state);
            break;
        case TONE_SCAN:
            _ui_drawToneScan(&ui_state);
            break;
#endif
#ifdef CONFIG_REPLAY_COMPACT
        case REPLAY_LIST:
            _ui_drawReplayList(&ui_state);
            break;
#endif
#ifdef CONFIG_SPECTRUM
        case SPECTRUM:
            _ui_drawSpectrum(&ui_state);
            break;
#endif
        // Flash backup and restore screen
        case MENU_BACKUP_RESTORE:
            _ui_drawMenuBackupRestore(&ui_state);
            break;
#ifdef CONFIG_CHLIST_EDIT
        // Programming menu
        case MENU_PROGRAM:
            _ui_drawMenuProgram(&ui_state);
            break;
#endif
#ifdef UI_TOOLS
        // Tools menu
        case MENU_TOOLS:
            _ui_drawMenuTools(&ui_state);
            break;
#endif
        // Flash backup screen
        case MENU_BACKUP:
            _ui_drawMenuBackup(&ui_state);
            break;
        // Flash restore screen
        case MENU_RESTORE:
            _ui_drawMenuRestore(&ui_state);
            break;
        // Info menu screen
        case MENU_INFO:
            _ui_drawMenuInfo(&ui_state);
            break;
        // About menu screen
        case MENU_ABOUT:
            _ui_drawMenuAbout(&ui_state);
            break;
#if defined(CONFIG_VOX) && defined(CONFIG_MIC_TEST)
        case MIC_TEST:
            _ui_drawMicTest(&ui_state);
            break;
#endif
#ifdef CONFIG_RTC
        // Time&Date settings screen
        case SETTINGS_TIMEDATE:
            _ui_drawSettingsTimeDate();
            break;
        // Time&Date settings screen, edit mode
        case SETTINGS_TIMEDATE_SET:
            _ui_drawSettingsTimeDateSet(&ui_state);
            break;
#endif
        // Display settings screen
        case SETTINGS_DISPLAY:
            _ui_drawSettingsDisplay(&ui_state);
            break;
#ifdef CONFIG_GPS
        // GPS settings screen
        case SETTINGS_GPS:
            _ui_drawSettingsGPS(&ui_state);
            break;
#endif
#ifdef CONFIG_M17
        // M17 settings screen
        case SETTINGS_M17:
            _ui_drawSettingsM17(&ui_state);
            break;
#endif
        // FM settings screen
        case SETTINGS_FM:
            _ui_drawSettingsFM(&ui_state);
            break;
        case TONE_PICK:
            _ui_drawTonePick(&ui_state);
            break;
#ifdef CONFIG_BCAST_FM
        case BCAST_FM:
            _ui_drawBcast(&ui_state);
            break;
#endif
#ifdef CONFIG_WEATHER
        case WEATHER:
            _ui_drawWeather(&ui_state);
            break;
#endif
#ifdef CONFIG_FM_DATA
        case APRS_LIST:
            _ui_drawAprsList(&ui_state);
            break;
        case APRS_DETAIL:
            _ui_drawAprsDetail(&ui_state);
            break;
        case PAGER_LIST:
            _ui_drawPagerList(&ui_state);
            break;
        case PAGER_DETAIL:
            _ui_drawPagerDetail(&ui_state);
            break;
#ifdef CONFIG_ACARS
        case ACARS_LIST:
            _ui_drawAircraftList(&ui_state);
            break;
        case ACARS_DETAIL:
            _ui_drawAircraftDetail(&ui_state);
            break;
#endif
#ifdef CONFIG_FM_SSTV
        case PICTURES:
            _ui_drawPictures(&ui_state);
            break;
#ifdef CONFIG_SAVED_PICTURES
        case PICTURES_SAVED:
        case PICTURE_VIEW:
            _ui_drawSavedPictures(&ui_state);
            break;
#endif
#ifdef CONFIG_SSTV_TX
        case PICTURE_SEND:
            _ui_drawSendPicture(&ui_state, _ui_sendWhyNot());
            break;
#endif
#endif
#endif
#ifdef CONFIG_NEARBY
        case NEARBY:
            _ui_drawNearby(&ui_state);
            break;
#endif
#ifdef CONFIG_SATELLITES
        case SATELLITES:
            _ui_drawSatellites(&ui_state);
            break;
        case SATELLITE_VIEW:
            _ui_drawSatellite(&ui_state);
            break;
#endif
#ifdef CONFIG_TETRA
        case TETRA_MESSAGES:
            _ui_drawTetraMessages(&ui_state);
            break;
        case TETRA_MESSAGE:
            _ui_drawTetraMessage(&ui_state);
            break;
        case TETRA_ACTIVITY:
            _ui_drawTetraActivity(&ui_state);
            break;
        case TETRA_ACTIVITY_DETAIL:
            _ui_drawTetraActivityDetail(&ui_state);
            break;
#endif
#ifdef CONFIG_SELFTEST
        case SELF_TEST:
            _ui_drawSelfTest(&ui_state);
            break;
#endif
#ifdef CONFIG_MEMCH_MENU
        case SETTINGS_MEMORY:
            _ui_drawSettingsMemory(&ui_state);
            break;
#ifdef CONFIG_MEMZONE
        case SETTINGS_ZONES:
            _ui_drawZones(&ui_state);
            break;
#endif
#endif
#ifdef CONFIG_CHLIST_EDIT
        case SETTINGS_CHLIST:
            _ui_drawChlist(&ui_state);
            break;
#endif
#ifdef CONFIG_TETRA
        // TETRA settings screen
        case SETTINGS_TETRA:
            _ui_drawSettingsTetra(&ui_state);
            break;
#endif
        case SETTINGS_ACCESSIBILITY:
            _ui_drawSettingsAccessibility(&ui_state);
            break;
#ifdef CONFIG_EXTRA_RAM
        case SETTINGS_EXTRA_RAM:
            _ui_drawExtraRam(&ui_state);
            break;
#endif
        // Screen to support resetting Settings and VFO to defaults
        case SETTINGS_RESET2DEFAULTS:
            _ui_drawSettingsReset2Defaults(&ui_state);
            break;
        // Screen to set frequency offset and step
        case SETTINGS_RADIO:
        case SETTINGS_REPEATER:
            _ui_drawSettingsRadio(&ui_state);
            break;
        case SETTINGS_KEYMAP:
            _ui_drawKeyMap(&ui_state);
            break;
        // Low battery screen
        case LOW_BAT:
            _ui_drawLowBatteryScreen();
            break;
    }

    // Instant replay playing, or a key's result: a banner over the top of the
    // main screens
    bool replayHere = (state.ui_screen == MAIN_VFO)
                   || (state.ui_screen == MAIN_MEM);
    #ifdef CONFIG_BCAST_FM
    replayHere = replayHere || (state.ui_screen == BCAST_FM);
    #endif
    if(replayHere)
        _ui_drawReplay();

    // If MACRO menu is active draw it
    if(macro_menu)
    {
        _ui_drawDarkOverlay();
        _ui_drawMacroMenu(&ui_state);
    }

    redraw_needed = false;
    return true;
}

bool ui_pushEvent(const uint8_t type, const uint32_t data)
{
    uint8_t newHead = (evQueue_wrPos + 1) % MAX_NUM_EVENTS;

    // Queue is full
    if(newHead == evQueue_rdPos) return false;

    // Preserve atomicity when writing the new element into the queue.
    event_t event;
    event.type    = type;
    event.payload = data;

    evQueue[evQueue_wrPos] = event;
    evQueue_wrPos = newHead;

    return true;
}

void ui_terminate()
{
}
