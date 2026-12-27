/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The memory scan across modes, with no hardware in it so that it can be
 * tested on the host: which modes it goes through, and which channel it
 * shows while the quick look (core/scan_look.h) finds nothing.
 */

#ifndef SCAN_ZONE_H
#define SCAN_ZONE_H

#include <stdbool.h>
#include <stdint.h>
#include "core/chlist.h"
#include "rtx/rtx.h"

#ifdef __cplusplus
extern "C" {
#endif

/** In a zone, the channel shown changes the mode at most this often, ms: the
 * look waits while a mode starts */
#define SCAN_SHOW_MODE_MS 1000

/**
 * @param mode: a channel's mode, turned on and built in.
 * @param zone: a zone is scanned: all its modes, whatever the setting says.
 * @param allModes: Settings > Scan > Modes is All modes.
 * @param from: the mode the scan started in.
 * @return true if the memory scan goes through channels of that mode. Not
 * TETRA: a control channel always transmits, the scan would stop there.
 */
static inline bool scanZone_mode(uint8_t mode, bool zone, bool allModes,
                                 uint8_t from)
{
    if (!zone && !allModes)
        return mode == from;
    switch (mode) {
        case OPMODE_FM:
        case OPMODE_M17:
        case OPMODE_DMR:
        case OPMODE_NXDN:
        case OPMODE_P25:
            return true;
        case OPMODE_DSTAR:
        case OPMODE_YSF:
        case OPMODE_DPMR:
            return zone;
        default:
            return false;
    }
}

/**
 * @param selected: the scan list picked (settings.scanList), 0 for all.
 * @param list: the channel's scan list, 0 for none.
 * @param skip: the channel list has it skipped.
 * @return true if the memory scan goes to the channel.
 */
static inline bool scanZone_listed(uint8_t selected, uint8_t list, bool skip)
{
    return !skip && (selected == 0 || list == selected);
}

/**
 * Nothing in the batch looked at: the channel shown next.
 *
 * @param at: the batch's channels.
 * @param modes: their modes.
 * @param n: how many.
 * @param all: they are all the channels scanned, not a part of them.
 * @param on: the channel shown now.
 * @param mode: its mode.
 * @param anyMode: the mode may change, else only one of the same mode.
 * @return its place in the batch, -1 to stay.
 */
static inline int scanZone_show(const uint32_t *at, const uint8_t *modes,
                                unsigned n, bool all, uint32_t on,
                                uint8_t mode, bool anyMode)
{
    unsigned from = 0;
    int go = -1;

    if (!all) {
        /* As far as the scan got */
        for (unsigned i = 0; i < n; i++)
            if (anyMode || modes[i] == mode)
                go = (int)i;
    } else {
        /* The one after that shown */
        for (unsigned i = 0; i < n; i++)
            if (at[i] == on)
                from = i + 1;
        for (unsigned k = 0; k < n && go < 0; k++)
            if (anyMode || modes[(from + k) % n] == mode)
                go = (int)((from + k) % n);
    }
    return (go >= 0 && at[go] == on) ? -1 : go;
}

/**
 * @return true if two list channels receive alike in a digital mode: a
 * signal without a call on one has none on the other. Any difference in
 * their codes counts (colour code, RAN rate, NAC...); names and keys do not.
 */
static inline bool scanZone_sameSignal(const struct chlistChannel *a,
                                       const struct chlistChannel *b)
{
    return a->mode != OPMODE_FM && a->mode == b->mode && a->rxHz == b->rxHz
        && a->bandwidth == b->bandwidth && a->flags == b->flags
        && a->rxTone == b->rxTone && a->txTone == b->txTone
        && a->toneFlags == b->toneFlags && a->spare == b->spare;
}

#ifdef __cplusplus
}
#endif

#endif /* SCAN_ZONE_H */
