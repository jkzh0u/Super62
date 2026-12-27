/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The radio's settings over the PC link: read as "key=value" text (the
 * settings packet, pclink_c62.h) and set by the "@s" command. A setting
 * changed here is changed as in the menus: state.settings, saved to flash a
 * few seconds later (saveOnChange(), state.c), and ui_settingsChanged()
 * applies the ones that need it (backlight, rtx).
 *
 * Only the settings built in are listed: the page shows what it is sent.
 * Every value is checked against the menu's own range.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __ZEPHYR__
#include <zephyr/kernel.h>
#else
#include <pthread.h>
#endif
#include "core/state.h"
#include "core/settings.h"
#include "core/ui.h"
#include "core/voicePrompts.h"
#include "core/startup_sound.h"
#include "rtx/rtx.h"
#ifdef CONFIG_ROGER_BEEP
#include "core/roger_beep.h"
#endif
/* Not the RT-950 Pro's: a computer does not make that one transmit */
#if defined(CONFIG_VOX) && !defined(CONFIG_VOX_TAP)
#define SET_VOX
#include "core/vox.h"
#endif
#ifdef CONFIG_TETRA_CALLREC
#include "protocols/TETRA/TetraCallRec.h"
#endif
#ifdef CONFIG_TETRA
#include "protocols/TETRA/TetraHunt.h"
#endif
#ifdef CONFIG_FM_SCRAMBLER
#include "core/fm_privacy.h"
#endif
#include "pclink_c62.h"

enum kind {
    NUMBER, /* min to max */
    ON,     /* 1 on, 0 off */
    SAVED,  /* a mode's bit in saveModes */
    MODE,   /* a mode turned on (1) or off: its bit in modesOff, inverted */
};

/* One setting: its key on the link, its range, and how to reach it */
struct item {
    const char *key;
    uint8_t kind;
    uint32_t min;
    uint32_t max;
    uint8_t mode; /* SAVED, MODE: the OPMODE_ */
};

/* The keys, as the page knows them (C62Settings on the website) */
static const struct item items[] = {
    /* Display */
    { "bri", NUMBER, 5, 100, 0 },
    { "tmr", NUMBER, TIMER_OFF, TIMER_1H, 0 },
    { "dimt", NUMBER, TIMER_OFF, TIMER_1H, 0 },
    { "diml", NUMBER, 0, DIM_LEVEL_MAX, 0 },
    { "bat", NUMBER, 0, 3, 0 },
    { "kpl", NUMBER, 0, 2, 0 },
    { "kfq", NUMBER, 0, 1, 0 },
/* Radio: every mode */
#ifdef CONFIG_SPK_BOOST
    { "spk", NUMBER, 0, 2, 0 },
#endif
    /* Sound, keys, transmit (settings.h) */
#ifdef CONFIG_STARTUP_SOUND
    { "bsnd", NUMBER, 0, STARTUP_SOUND_STYLES - 1, 0 },
#endif
#ifdef CONFIG_REPLAY
    { "p2", NUMBER, 0, P2_KEYS - 1, 0 },
    /* Programmable keys, enum p2Key; p2l 0 also "stop the replay" */
    { "p2l", NUMBER, 0, P2_KEYS - 1, 0 },
    { "rds", NUMBER, 0, P2_KEYS - 1, 0 },
    { "rdl", NUMBER, 0, P2_KEYS - 1, 0 },
#ifdef CONFIG_TORCH
    { "p1s", NUMBER, 0, P2_KEYS - 1, 0 },
    { "p1l", NUMBER, 0, P2_KEYS - 1, 0 },
#endif
#endif
    { "txto", NUMBER, 0, 5, 0 },
    { "alock", NUMBER, 0, 255, 0 },
    { "kbeep", ON, 0, 1, 0 },
#ifdef CONFIG_BLUETOOTH
    { "bt", ON, 0, 1, 0 },
#endif
    { "txoff", ON, 0, 1, 0 },
    { "bcl", ON, 0, 1, 0 },
    { "lowbat", NUMBER, 0, 50, 0 },
#ifdef CONFIG_ROGER_BEEP
    { "tp", NUMBER, 0, TALK_PERMIT_STYLES - 1, 0 },
    { "rog", NUMBER, 0, ROGER_BEEP_STYLES - 1, 0 },
#endif
#ifdef SET_VOX
    { "vox", NUMBER, 0, VOX_LEVELS, 0 },
    { "voxd", NUMBER, 0, VOX_DELAYS - 1, 0 },
#endif
#ifdef CONFIG_FM_SCRAMBLER
    { "scr", NUMBER, 0, FM_SCRAMBLER_CODES, 0 },
#endif
#ifdef CONFIG_FM_VSC
    { "vsc", ON, 0, 1, 0 },
#endif
#ifdef CONFIG_SCAN
    { "scanr", NUMBER, 0, 2, 0 },
    { "scanall", ON, 0, 1, 0 },
    /* Range scan and Dual-Watch: frequencies in Hz, 0 not set */
    { "scanlo", NUMBER, 0, 999999999, 0 },
    { "scanhi", NUMBER, 0, 999999999, 0 },
    { "scanst", NUMBER, 0, 13, 0 },
    { "dw", ON, 0, 1, 0 },
    { "dwf", NUMBER, 0, 999999999, 0 },
#endif
/* Modes on or off */
#ifdef CONFIG_M17
    { "mon", MODE, 0, 1, OPMODE_M17 },
#endif
#ifdef CONFIG_TETRA
    { "ton", MODE, 0, 1, OPMODE_TETRA },
#endif
#ifdef CONFIG_DMR_RX
    { "don", MODE, 0, 1, OPMODE_DMR },
#endif
#ifdef CONFIG_NXDN_RX
    { "non", MODE, 0, 1, OPMODE_NXDN },
#endif
#ifdef CONFIG_P25_RX
    { "pon", MODE, 0, 1, OPMODE_P25 },
#endif
#ifdef CONFIG_DSTAR
    { "son", MODE, 0, 1, OPMODE_DSTAR },
#endif
#ifdef CONFIG_YSF
    { "yon", MODE, 0, 1, OPMODE_YSF },
#endif
#ifdef CONFIG_DPMR
    { "ron", MODE, 0, 1, OPMODE_DPMR },
#endif
    /* FM */
    { "sql", NUMBER, 0, 15, 0 },
#ifdef CONFIG_DTMF
    { "hash", NUMBER, 0, 1, 0 },
#endif
#ifdef CONFIG_TETRA_CALLREC
    { "fmsave", SAVED, 0, 1, OPMODE_FM },
#endif
/* M17 */
#ifdef CONFIG_M17
    { "can", NUMBER, 0, 15, 0 },
    { "canrx", ON, 0, 1, 0 },
#ifdef CONFIG_TETRA_CALLREC
    { "m17save", SAVED, 0, 1, OPMODE_M17 },
#endif
#endif
/* TETRA: on means the feature is on (the settings store "off" bits) */
#ifdef CONFIG_TETRA
    { "tfol", ON, 0, 1, 0 },
    { "tjoin", ON, 0, 1, 0 },
    { "troam", ON, 0, 1, 0 },
    { "talarm", ON, 0, 1, 0 },
    { "tkeep", ON, 0, 1, 0 },
    { "tlast", ON, 0, 1, 0 },
#ifdef CONFIG_TETRA_CALLREC
    { "tsave", NUMBER, 0, CALLREC_MODES - 1, 0 },
#endif
#ifdef CONFIG_TETRA_AFC
    { "tafc", ON, 0, 1, 0 },
#endif
    { "tfrq", ON, 0, 1, 0 },
    { "tcc", ON, 0, 1, 0 },
    { "tcn", NUMBER, 0, 2, 0 }, /* 0 auto, 1 MNC only, 2 off */
    { "tcl", ON, 0, 1, 0 },
    { "tauto", ON, 0, 1, 0 },
    { "tspan", NUMBER, 0, 2, 0 }, /* 0 +-5 MHz, 1 +-2, 2 +-10 */
    /* TETRA finder > Scan range: Hz, 0 not set */
    { "thlo", NUMBER, 0, TETRA_HUNT_RX_MAX_HZ, 0 },
    { "thhi", NUMBER, 0, TETRA_HUNT_RX_MAX_HZ, 0 },
#endif
/* DMR */
#ifdef CONFIG_DMR_RX
    { "slot", NUMBER, 0, 2, 0 },
    { "cc", NUMBER, 0, 16, 0 },
#ifdef CONFIG_TETRA_CALLREC
    { "dsave", SAVED, 0, 1, OPMODE_DMR },
#endif
#ifdef CONFIG_DMR_TX
    { "dtxcc", NUMBER, 0, 16, 0 },
    { "dtxts", NUMBER, 0, 1, 0 },
    { "dtxtg", NUMBER, 0, 16777215, 0 },
    { "dtxid", NUMBER, 0, 16777215, 0 },
#endif
#endif
/* NXDN */
#ifdef CONFIG_NXDN_RX
    { "nrate", NUMBER, 0, 1, 0 }, /* The VFO's: 0 NXDN48, 1 NXDN96 */
    { "nran", NUMBER, 0, 64, 0 },
    { "nfol", ON, 0, 1, 0 },
    { "nhide", ON, 0, 1, 0 },
#ifdef CONFIG_NXDN_TX
    { "ntxran", NUMBER, 0, 64, 0 },
    { "ntxtg", NUMBER, 0, 65535, 0 },
    { "ntxid", NUMBER, 0, 65535, 0 },
#endif
#ifdef CONFIG_TETRA_CALLREC
    { "nsave", SAVED, 0, 1, OPMODE_NXDN },
#endif
#endif
/* dPMR: the channel code received + 1, 0 any */
#ifdef CONFIG_DPMR
    { "rcc", NUMBER, 0, 64, 0 },
#ifdef CONFIG_DPMR_TX
    /* The code sent + 1, 0 the frequency's; the IDs as sent, 24 bits
     * (DpmrTx.h), 0 the built-in ones */
    { "rtxcc", NUMBER, 0, 64, 0 },
    { "rtxto", NUMBER, 0, 16777215, 0 },
    { "rtxid", NUMBER, 0, 16777215, 0 },
#endif
#endif
/* P25 */
#ifdef CONFIG_P25_RX
    { "pfol", ON, 0, 1, 0 },
    { "phide", ON, 0, 1, 0 },
    { "plist", ON, 0, 1, 0 },
#ifdef CONFIG_P25_TX
    { "ptxtg", NUMBER, 0, 65535, 0 },
    { "ptxid", NUMBER, 0, 16777215, 0 },
#endif
#ifdef CONFIG_TETRA_CALLREC
    { "psave", SAVED, 0, 1, OPMODE_P25 },
#endif
#endif
    /* Accessibility */
    { "latch", ON, 0, 1, 0 },
#ifndef CONFIG_NO_VOICE /* Key beep, above, is what is left without it */
    { "vp", NUMBER, vpNone, vpHigh, 0 },
    { "phon", ON, 0, 1, 0 },
#endif
};

#define ITEMS (sizeof(items) / sizeof(items[0]))

/* Callsign and M17 meta text: printable, no tab (the link's separator) */
#define CALLSIGN_MAX (sizeof(((settings_t *)0)->callsign) - 1)
#define META_MAX (sizeof(((settings_t *)0)->M17_meta_text) - 1)

/* The value of an item, from a copy of the settings */
static uint32_t get(const settings_t *s, const struct item *it)
{
    const char *k = it->key;
    if (it->kind == SAVED)
        return (s->saveModes >> it->mode) & 1;
    if (it->kind == MODE)
        return !settings_modeOff(s, it->mode);
    if (!strcmp(k, "bri"))
        return s->brightness;
    if (!strcmp(k, "tmr"))
        return s->display_timer;
    if (!strcmp(k, "dimt"))
        return s->dimTimer;
    if (!strcmp(k, "diml"))
        return s->dimLevel;
    if (!strcmp(k, "bat"))
        return s->batteryStyle;
    if (!strcmp(k, "sql"))
        return s->sqlLevel;
#ifdef CONFIG_SPK_BOOST
    if (!strcmp(k, "spk"))
        return s->spkBoost;
#endif
#ifdef CONFIG_TORCH
    if (!strcmp(k, "p1"))
        return s->p1Key;
#endif
#ifdef CONFIG_STARTUP_SOUND
    if (!strcmp(k, "bsnd"))
        return s->bootSound;
#endif
#ifdef CONFIG_REPLAY
    if (!strcmp(k, "p2"))
        return s->p2Key;
    if (!strcmp(k, "p2l"))
        return settings_keyLong(s->p2Long);
    if (!strcmp(k, "rds"))
        return settings_redShort(s);
    if (!strcmp(k, "rdl"))
        return settings_redLong(s);
#ifdef CONFIG_TORCH
    if (!strcmp(k, "p1s"))
        return settings_p1Short(s);
    if (!strcmp(k, "p1l"))
        return settings_keyLong(s->p1Long);
#endif
#endif
    if (!strcmp(k, "txto"))
        return s->txTimeout;
    if (!strcmp(k, "alock"))
        return s->autoLock;
    if (!strcmp(k, "kbeep"))
        return s->keyBeep;
#ifdef CONFIG_BLUETOOTH
    if (!strcmp(k, "bt"))
        return s->bluetooth;
#endif
    if (!strcmp(k, "txoff"))
        return s->txOff;
    if (!strcmp(k, "bcl"))
        return s->busyLockout;
    if (!strcmp(k, "kpl"))
        return s->keypadLight;
    if (!strcmp(k, "kfq"))
        return s->vfoKeepFreq;
    if (!strcmp(k, "lowbat"))
        return s->lowBatPct;
#ifdef CONFIG_ROGER_BEEP
    if (!strcmp(k, "tp"))
        return s->talkPermit;
    if (!strcmp(k, "rog"))
        return s->rogerBeep;
#endif
#ifdef CONFIG_SCAN
    if (!strcmp(k, "scanr"))
        return s->scanResume;
    if (!strcmp(k, "scanall"))
        return s->scanAllModes;
    if (!strcmp(k, "scanlo"))
        return s->scanRangeLo;
    if (!strcmp(k, "scanhi"))
        return s->scanRangeHi;
    if (!strcmp(k, "scanst"))
        return s->scanRangeStep;
    if (!strcmp(k, "dw"))
        return s->dwEnabled;
    if (!strcmp(k, "dwf"))
        return s->dwFreq;
#endif
#ifdef SET_VOX
    if (!strcmp(k, "vox"))
        return s->voxLevel;
    if (!strcmp(k, "voxd"))
        return s->voxDelay;
#endif
#ifdef CONFIG_FM_SCRAMBLER
    if (!strcmp(k, "scr"))
        return s->fmScrambler;
#endif
#ifdef CONFIG_FM_VSC
    if (!strcmp(k, "vsc"))
        return s->fmVsc;
#endif
#ifdef CONFIG_DTMF
    if (!strcmp(k, "hash"))
        return s->txHash1750;
#endif
#ifdef CONFIG_M17
    if (!strcmp(k, "can"))
        return s->m17_can;
    if (!strcmp(k, "canrx"))
        return s->m17_can_rx;
#endif
#ifdef CONFIG_TETRA
    if (!strcmp(k, "tfol"))
        return !s->tetraFollowOff;
    if (!strcmp(k, "tjoin"))
        return !s->tetraJoinOff;
    if (!strcmp(k, "troam"))
        return !s->tetraRoamOff;
    if (!strcmp(k, "talarm"))
        return !s->tetraAlarmOff;
    if (!strcmp(k, "tkeep"))
        return !s->tetraFilterReset;
    if (!strcmp(k, "tlast"))
        return !s->tetraLastCallOff;
#ifdef CONFIG_TETRA_CALLREC
    if (!strcmp(k, "tsave"))
        return s->tetraSaveCalls;
#endif
#ifdef CONFIG_TETRA_AFC
    if (!strcmp(k, "tafc"))
        return !s->tetraAfcOff;
#endif
    if (!strcmp(k, "tfrq"))
        return s->tetraFreqAlways != 0;
    if (!strcmp(k, "tcc"))
        return !(s->tetraCellHide & 0x01);
    if (!strcmp(k, "tcn"))
        return (s->tetraCellHide & 0x02) ? 2 : (s->tetraCellHide & 0x08) ? 1 : 0;
    if (!strcmp(k, "tcl"))
        return !(s->tetraCellHide & 0x04);
    if (!strcmp(k, "tauto"))
        return !s->tetraHuntOff;
    if (!strcmp(k, "tspan"))
        return s->tetraHuntSpan;
    if (!strcmp(k, "thlo"))
        return s->tetraHuntLo;
    if (!strcmp(k, "thhi"))
        return s->tetraHuntHi;
#endif
#ifdef CONFIG_DMR_RX
    if (!strcmp(k, "slot"))
        return s->dmrSlotFilter;
    if (!strcmp(k, "cc"))
        return s->dmrColourCode;
#ifdef CONFIG_DMR_TX
    if (!strcmp(k, "dtxcc"))
        return s->dmrTxCc;
    if (!strcmp(k, "dtxts"))
        return s->dmrTxSlot;
    if (!strcmp(k, "dtxtg"))
        return s->dmrTxTg;
    if (!strcmp(k, "dtxid"))
        return s->dmrTxId;
#endif
#endif
#ifdef CONFIG_NXDN_RX
    if (!strcmp(k, "nrate"))
        return s->nxdnRate;
    if (!strcmp(k, "nran"))
        return s->nxdnRan;
    if (!strcmp(k, "nfol"))
        return !s->nxdnNoFollow;
    if (!strcmp(k, "nhide"))
        return s->nxdnHideEnc;
#ifdef CONFIG_NXDN_TX
    if (!strcmp(k, "ntxran"))
        return s->nxdnTxRan;
    if (!strcmp(k, "ntxtg"))
        return s->nxdnTxTg;
    if (!strcmp(k, "ntxid"))
        return s->nxdnTxId;
#endif
#endif
#ifdef CONFIG_DPMR
    if (!strcmp(k, "rcc"))
        return s->dpmrCode;
#ifdef CONFIG_DPMR_TX
    if (!strcmp(k, "rtxcc"))
        return s->dpmrTxCode;
    if (!strcmp(k, "rtxto"))
        return s->dpmrTxTo;
    if (!strcmp(k, "rtxid"))
        return s->dpmrTxId;
#endif
#endif
#ifdef CONFIG_P25_RX
    if (!strcmp(k, "pfol"))
        return !s->p25NoFollow;
    if (!strcmp(k, "phide"))
        return s->p25HideEnc;
    if (!strcmp(k, "plist"))
        return s->p25Listed;
#ifdef CONFIG_P25_TX
    if (!strcmp(k, "ptxtg"))
        return s->p25TxTg;
    if (!strcmp(k, "ptxid"))
        return s->p25TxId;
#endif
#endif
    if (!strcmp(k, "latch"))
        return s->macroMenuLatch;
    if (!strcmp(k, "vp"))
        return s->vpLevel;
    if (!strcmp(k, "phon"))
        return s->vpPhoneticSpell;
    return 0;
}

/* Set an item, the value already in its range; state_mutex held */
static void set(settings_t *s, const struct item *it, uint32_t v)
{
    const char *k = it->key;
    if (it->kind == SAVED) {
        if (v)
            s->saveModes |= (uint8_t)(1u << it->mode);
        else
            s->saveModes &= (uint8_t) ~(1u << it->mode);
        return;
    }
    if (it->kind == MODE) {
        settings_setModeOff(s, it->mode, !v);
        return;
    }
    if (!strcmp(k, "bri"))
        s->brightness = v;
    else if (!strcmp(k, "tmr"))
        s->display_timer = v;
    else if (!strcmp(k, "dimt"))
        s->dimTimer = v;
    else if (!strcmp(k, "diml"))
        /* 0 is the default level; else at least the menu's lowest */
        s->dimLevel = (v != 0 && v < DIM_LEVEL_MIN) ? DIM_LEVEL_MIN : v;
    else if (!strcmp(k, "bat"))
        s->batteryStyle = v;
    else if (!strcmp(k, "sql"))
        s->sqlLevel = v;
#ifdef CONFIG_SPK_BOOST
    else if (!strcmp(k, "spk"))
        s->spkBoost = v;
#endif
#ifdef CONFIG_TORCH
    else if (!strcmp(k, "p1"))
    {
        s->p1Key = (v < P1_KEYS) ? v : P1_TORCH;
        s->p1Short = 0; /* p1Key again */
    }
#endif
#ifdef CONFIG_STARTUP_SOUND
    else if (!strcmp(k, "bsnd"))
        s->bootSound = v;
#endif
#ifdef CONFIG_REPLAY
    else if (!strcmp(k, "p2"))
        s->p2Key = v;
    else if (!strcmp(k, "p2l"))
        s->p2Long = (uint8_t)(v + 1);
    else if (!strcmp(k, "rds"))
        s->redShort = (uint8_t)(v + 1);
    else if (!strcmp(k, "rdl"))
        s->redLong = (uint8_t)(v + 1);
#ifdef CONFIG_TORCH
    else if (!strcmp(k, "p1s"))
        s->p1Short = (uint8_t)(v + 1);
    else if (!strcmp(k, "p1l"))
        s->p1Long = (uint8_t)(v + 1);
#endif
#endif
    else if (!strcmp(k, "txto"))
        s->txTimeout = v;
    else if (!strcmp(k, "alock"))
        s->autoLock = (v == 0 || v >= 5) ? v : 5;
    else if (!strcmp(k, "kbeep"))
        s->keyBeep = v;
#ifdef CONFIG_BLUETOOTH
    else if (!strcmp(k, "bt"))
        s->bluetooth = v;
#endif
    else if (!strcmp(k, "txoff"))
        s->txOff = v;
    else if (!strcmp(k, "bcl"))
        s->busyLockout = v;
    else if (!strcmp(k, "kpl"))
        s->keypadLight = v;
    else if (!strcmp(k, "kfq"))
        s->vfoKeepFreq = v;
    else if (!strcmp(k, "lowbat"))
        s->lowBatPct = v;
#ifdef CONFIG_ROGER_BEEP
    else if (!strcmp(k, "tp"))
        s->talkPermit = v;
    else if (!strcmp(k, "rog"))
        s->rogerBeep = v;
#endif
#ifdef CONFIG_SCAN
    else if (!strcmp(k, "scanr"))
        s->scanResume = v;
    else if (!strcmp(k, "scanall"))
        s->scanAllModes = v;
    else if (!strcmp(k, "scanlo"))
        s->scanRangeLo = v;
    else if (!strcmp(k, "scanhi"))
        s->scanRangeHi = v;
    else if (!strcmp(k, "scanst"))
        s->scanRangeStep = (v <= n_freq_steps) ? v : 0;
    else if (!strcmp(k, "dw"))
        s->dwEnabled = v;
    else if (!strcmp(k, "dwf"))
        s->dwFreq = v;
#endif
#ifdef SET_VOX
    else if (!strcmp(k, "vox"))
        s->voxLevel = v;
    else if (!strcmp(k, "voxd"))
        s->voxDelay = v;
#endif
#ifdef CONFIG_FM_SCRAMBLER
    else if (!strcmp(k, "scr"))
        s->fmScrambler = v;
#endif
#ifdef CONFIG_FM_VSC
    else if (!strcmp(k, "vsc"))
        s->fmVsc = v;
#endif
#ifdef CONFIG_DTMF
    else if (!strcmp(k, "hash"))
        s->txHash1750 = v;
#endif
#ifdef CONFIG_M17
    else if (!strcmp(k, "can"))
        s->m17_can = v;
    else if (!strcmp(k, "canrx"))
        s->m17_can_rx = v;
#endif
#ifdef CONFIG_TETRA
    else if (!strcmp(k, "tfol"))
        s->tetraFollowOff = !v;
    else if (!strcmp(k, "tjoin"))
        s->tetraJoinOff = !v;
    else if (!strcmp(k, "troam"))
        s->tetraRoamOff = !v;
    else if (!strcmp(k, "talarm"))
        s->tetraAlarmOff = !v;
    else if (!strcmp(k, "tkeep"))
        s->tetraFilterReset = !v;
    else if (!strcmp(k, "tlast"))
        s->tetraLastCallOff = !v;
#ifdef CONFIG_TETRA_CALLREC
    else if (!strcmp(k, "tsave"))
        s->tetraSaveCalls = v;
#endif
#ifdef CONFIG_TETRA_AFC
    else if (!strcmp(k, "tafc"))
        s->tetraAfcOff = !v;
#endif
    else if (!strcmp(k, "tfrq"))
        s->tetraFreqAlways = (v != 0);
    else if (!strcmp(k, "tcc"))
        s->tetraCellHide = v ? (s->tetraCellHide & ~0x01) : (s->tetraCellHide | 0x01);
    else if (!strcmp(k, "tcn"))
        s->tetraCellHide = (uint8_t)((s->tetraCellHide & ~0x0a)
                                     | (v == 2 ? 0x02 : v == 1 ? 0x08 : 0));
    else if (!strcmp(k, "tcl"))
        s->tetraCellHide = v ? (s->tetraCellHide & ~0x04) : (s->tetraCellHide | 0x04);
    else if (!strcmp(k, "tauto"))
        s->tetraHuntOff = !v;
    else if (!strcmp(k, "tspan"))
        s->tetraHuntSpan = v;
    /* Below what the receiver tunes: not set */
    else if (!strcmp(k, "thlo"))
        s->tetraHuntLo = (v >= TETRA_HUNT_RX_MIN_HZ) ? v : 0;
    else if (!strcmp(k, "thhi"))
        s->tetraHuntHi = (v >= TETRA_HUNT_RX_MIN_HZ) ? v : 0;
#endif
#ifdef CONFIG_DMR_RX
    else if (!strcmp(k, "slot"))
        s->dmrSlotFilter = v;
    else if (!strcmp(k, "cc"))
        s->dmrColourCode = v;
#ifdef CONFIG_DMR_TX
    else if (!strcmp(k, "dtxcc"))
        s->dmrTxCc = v;
    else if (!strcmp(k, "dtxts"))
        s->dmrTxSlot = (v != 0);
    else if (!strcmp(k, "dtxtg"))
        s->dmrTxTg = v;
    else if (!strcmp(k, "dtxid"))
        s->dmrTxId = v;
#endif
#endif
#ifdef CONFIG_NXDN_RX
    else if (!strcmp(k, "nrate"))
        s->nxdnRate = (v != 0);
    else if (!strcmp(k, "nran"))
        s->nxdnRan = v;
    else if (!strcmp(k, "nfol"))
        s->nxdnNoFollow = !v;
    else if (!strcmp(k, "nhide"))
        s->nxdnHideEnc = v;
#ifdef CONFIG_NXDN_TX
    else if (!strcmp(k, "ntxran"))
        s->nxdnTxRan = v;
    else if (!strcmp(k, "ntxtg"))
        s->nxdnTxTg = v;
    else if (!strcmp(k, "ntxid"))
        s->nxdnTxId = v;
#endif
#endif
#ifdef CONFIG_DPMR
    else if (!strcmp(k, "rcc"))
        s->dpmrCode = v;
#ifdef CONFIG_DPMR_TX
    else if (!strcmp(k, "rtxcc"))
        s->dpmrTxCode = v;
    else if (!strcmp(k, "rtxto"))
        s->dpmrTxTo = v;
    else if (!strcmp(k, "rtxid"))
        s->dpmrTxId = v;
#endif
#endif
#ifdef CONFIG_P25_RX
    else if (!strcmp(k, "pfol"))
        s->p25NoFollow = !v;
    else if (!strcmp(k, "phide"))
        s->p25HideEnc = v;
    else if (!strcmp(k, "plist"))
        s->p25Listed = v;
#ifdef CONFIG_P25_TX
    else if (!strcmp(k, "ptxtg"))
        s->p25TxTg = v;
    else if (!strcmp(k, "ptxid"))
        s->p25TxId = v;
#endif
#endif
    else if (!strcmp(k, "latch"))
        s->macroMenuLatch = v;
    else if (!strcmp(k, "vp"))
        s->vpLevel = v;
    else if (!strcmp(k, "phon"))
        s->vpPhoneticSpell = v;
}

size_t pclink_settingsText(char *buf, size_t cap)
{
    settings_t s;
    pthread_mutex_lock(&state_mutex);
    s = state.settings;
    pthread_mutex_unlock(&state_mutex);

    size_t n = 0;
    for (size_t i = 0; i < ITEMS && n < cap; i++) {
        int w = snprintf(buf + n, cap - n, "%s%s=%lu", n ? "\t" : "",
                         items[i].key, (unsigned long)get(&s, &items[i]));
        if (w < 0 || (size_t)w >= cap - n)
            return n;
        n += w;
    }
#ifdef CONFIG_M17
    s.callsign[CALLSIGN_MAX] = '\0';
    s.M17_meta_text[META_MAX] = '\0';
    int w = snprintf(buf + n, cap - n, "\tcall=%s\tmeta=%s", s.callsign,
                     s.M17_meta_text);
    if (w > 0 && (size_t)w < cap - n)
        n += w;
#endif
    s.bootMsg[sizeof(s.bootMsg) - 1] = '\0';
    int wb = snprintf(buf + n, cap - n, "\tbmsg=%s", s.bootMsg);
    if (wb > 0 && (size_t)wb < cap - n)
        n += wb;
    wb = snprintf(buf + n, cap - n, "\tmicg=%d", s.micGain);
    if (wb > 0 && (size_t)wb < cap - n)
        n += wb;
#ifdef CONFIG_DV_TX
    wb = snprintf(buf + n, cap - n, "\tdsrpt=%.8s\tdsur=%.8s", s.dstarRpt,
                  s.dstarUr);
    if (wb > 0 && (size_t)wb < cap - n)
        n += wb;
#endif
    return n;
}

/* Printable ASCII, no tab, at most max characters */
static bool textOk(const char *v, size_t max)
{
    size_t len = strlen(v);
    if (len > max)
        return false;
    for (size_t i = 0; i < len; i++)
        if (v[i] < 0x20 || v[i] > 0x7e)
            return false;
    return true;
}

bool pclink_settingsSet(const char *key, const char *value)
{
    if (!strcmp(key, "bmsg")) {
        size_t max = sizeof(state.settings.bootMsg) - 1;
        if (!textOk(value, max))
            return false;
        pthread_mutex_lock(&state_mutex);
        memset(state.settings.bootMsg, 0, max + 1);
        memcpy(state.settings.bootMsg, value, strlen(value));
        pthread_mutex_unlock(&state_mutex);
        ui_settingsChanged();
        return true;
    }
    if (!strcmp(key, "micg")) {
        char *end;
        long v = strtol(value, &end, 10);
        if (end == value || *end != '\0' || v < -MIC_GAIN_MAX
            || v > MIC_GAIN_MAX)
            return false;
        pthread_mutex_lock(&state_mutex);
        state.settings.micGain = (int8_t)v;
        pthread_mutex_unlock(&state_mutex);
        ui_settingsChanged();
        return true;
    }
#ifdef CONFIG_DV_TX
    bool rpt = !strcmp(key, "dsrpt");
    if (rpt || !strcmp(key, "dsur")) {
        size_t max = sizeof(state.settings.dstarRpt);
        if (!textOk(value, max))
            return false;
        pthread_mutex_lock(&state_mutex);
        char *to = rpt ? state.settings.dstarRpt : state.settings.dstarUr;
        memset(to, 0, max);
        memcpy(to, value, strlen(value));
        pthread_mutex_unlock(&state_mutex);
        ui_settingsChanged();
        return true;
    }
#endif
#ifdef CONFIG_M17
    bool call = !strcmp(key, "call");
    if (call || !strcmp(key, "meta")) {
        size_t max = call ? CALLSIGN_MAX : META_MAX;
        if (!textOk(value, max) || (call && value[0] == '\0'))
            return false;
        pthread_mutex_lock(&state_mutex);
        char *to = call ? state.settings.callsign :
                          state.settings.M17_meta_text;
        memset(to, 0, max + 1);
        memcpy(to, value, strlen(value));
        pthread_mutex_unlock(&state_mutex);
        ui_settingsChanged();
        return true;
    }
#endif
    for (size_t i = 0; i < ITEMS; i++) {
        if (strcmp(key, items[i].key))
            continue;
        char *end;
        unsigned long v = strtoul(value, &end, 10);
        if (end == value || *end != '\0' || v < items[i].min
            || v > items[i].max)
            return false;
        pthread_mutex_lock(&state_mutex);
        set(&state.settings, &items[i], (uint32_t)v);
        pthread_mutex_unlock(&state_mutex);
        ui_settingsChanged();
        return true;
    }
    return false;
}
