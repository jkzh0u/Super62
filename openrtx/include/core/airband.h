/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AIRBAND_H
#define AIRBAND_H

#include <stdbool.h>
#include <stdint.h>
#include "core/cps.h"
#include "rtx/rtx.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The VHF air band's voice channels: AM everywhere in the world. With
 * CONFIG_AIRBAND_AM the beacons below them too, some with a voice */
#ifdef CONFIG_AIRBAND_AM
#define AIRBAND_MIN_HZ 108000000u
#else
#define AIRBAND_MIN_HZ 118000000u
#endif
#define AIRBAND_END_HZ 137000000u /**< Not in it */

/** @return true for a frequency of the VHF air band */
static inline bool airBand_has(uint32_t hz)
{
    return (hz >= AIRBAND_MIN_HZ) && (hz < AIRBAND_END_HZ);
}

/**
 * The VFO was tuned: AM on the way into the air band, FM on the way out.
 * Within it nothing changes, so FM picked there stays.
 *
 * @param ch: the VFO, on its new frequency.
 * @param from: the frequency it was on, Hz.
 */
static inline void airBand_follow(channel_t *ch, uint32_t from)
{
    if (ch->mode != OPMODE_FM)
        return;
    bool was = airBand_has(from);
    bool is = airBand_has(ch->rx_frequency);
    if (was != is)
        ch->am = is ? 1 : 0;
}

/**
 * Whether Dual-Watch's B, which has no mode of its own, is heard in AM.
 *
 * @param hz: B's frequency, Hz.
 * @param aHz: A's (the channel's).
 * @param aAm: A is in AM.
 */
static inline bool airBand_watchAm(uint32_t hz, uint32_t aHz, bool aAm)
{
    return airBand_has(hz) || (aAm && !airBand_has(aHz));
}

#ifdef __cplusplus
}
#endif

#endif /* AIRBAND_H */
