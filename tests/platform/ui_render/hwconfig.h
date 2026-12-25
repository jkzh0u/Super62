/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Display and UI settings of the Retevis C62 for the UI render tool, from
 * platform/targets/c62/hwconfig.h and c62.dts. Keep them in step.
 */

#ifndef HWCONFIG_H
#define HWCONFIG_H

#define CONFIG_SCREEN_WIDTH 160
#ifdef UI_RENDER_RT950
#define CONFIG_UI_PALETTE
/* Radtel RT-950 Pro: 240 x 320, from platform/targets/rt950/hwconfig.h */
#define CONFIG_SCREEN_HEIGHT 213
#define CONFIG_GFX_SCALED
#define CONFIG_SPLASH_NUMBER "950"
#define CONFIG_UI_TALL
#ifndef GFX_DL_MAX
#define GFX_DL_MAX 5120
#endif
#else
#define CONFIG_SCREEN_HEIGHT 128
#endif
#define CONFIG_PIX_FMT_RGB565
#define CONFIG_GFX_DISPLAY_LIST
#define CONFIG_SCREEN_BRIGHTNESS
/* Shortcut menu drawn as a grid shaped like the keypad */
#define CONFIG_UI_MACRO_GRID
#define CONFIG_UI_FM_SCREEN
#define CONFIG_UI_STATUS_BAR
#define CONFIG_VOLUME_NOT_READ
#define CONFIG_ROGER_BEEP
#define CONFIG_DCS
#define CONFIG_FAST_COPY
#define CONFIG_SPECTRUM
#define CONFIG_SCAN
#define CONFIG_VOX
#define CONFIG_MIC_GAIN 13
#define CONFIG_SPK_BOOST
#define CONFIG_SETTINGS_NR_GAP
#define CONFIG_BCAST_FM
#define CONFIG_REPLAY
#define CONFIG_DTMF
#define CONFIG_FM_SCRAMBLER
#define CONFIG_FM_VSC
#define CONFIG_SELFTEST
#define CONFIG_MIC_TEST
#define CONFIG_TETRA_CALLREC
#define CONFIG_MEMCH
#define CONFIG_CHLIST_EDIT
#define CONFIG_DMR_RX
#define CONFIG_DMR_TX
#define CONFIG_NXDN_RX
#define CONFIG_NXDN_TX
#define CONFIG_DPMR
#define CONFIG_DPMR_TX
#define CONFIG_P25_RX
#define CONFIG_DSTAR
#define CONFIG_YSF
#define CONFIG_DV_TX
#define CONFIG_TETRA_LOG
#define CONFIG_TETRA_AFC
#define CONFIG_BAT_LIION
#define CONFIG_BAT_NCELLS 2
#define CONFIG_M17
#define CONFIG_TETRA

#endif /* HWCONFIG_H */

/* As the C62: the start screen and About logo */
#define CONFIG_SPLASH_LOGO "S U P E R\n6 2"

/* As the C62: the wide battery icon with its charge */
#define CONFIG_BATTERY_PERCENT_ICON
