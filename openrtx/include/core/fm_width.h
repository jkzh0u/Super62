/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The FM mode's width: FM 12.5 or 25 kHz, AM (the 25 kHz filter) or AM
 * narrow (the 12.5 kHz one).
 *
 * A channel_t keeps AM in `am` and has bit 1 of `bandwidth` for AM narrow,
 * so that the FM width in bit 0 is still there after AM. Bit 1 is set in AM
 * only. In a channel list the width byte is 0, 1 (FM 12.5, 25), 3 (AM) or
 * 2 (AM narrow).
 */

#ifndef FM_WIDTH_H
#define FM_WIDTH_H

#include <stdbool.h>
#include <stdint.h>
#include "core/cps.h"
#include "rtx/rtx.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FM_WIDTH_AM_NARROW 2u /**< In channel_t's bandwidth, with am */

/** AM on or off, the FM width kept */
static inline void fmWidth_setAm(channel_t *ch, bool am, bool narrow)
{
    ch->am = am ? 1 : 0;
    ch->bandwidth = (uint8_t)((ch->bandwidth & 1u)
                              | ((am && narrow) ? FM_WIDTH_AM_NARROW : 0u));
}

/** @return true in AM with the narrow filter */
static inline bool fmWidth_amNarrow(const channel_t *ch)
{
    return ch->am && (ch->bandwidth & FM_WIDTH_AM_NARROW);
}

/** @return the filter to receive with, BW_12_5 or BW_25 */
static inline uint8_t fmWidth_filter(const channel_t *ch)
{
    if (ch->am)
        return fmWidth_amNarrow(ch) ? BW_12_5 : BW_25;
    return (ch->bandwidth & 1u) ? BW_25 : BW_12_5;
}

/** The next in turn: 12.5 kHz, 25 kHz, AM, AM narrow */
static inline void fmWidth_next(channel_t *ch)
{
    if (ch->am && !fmWidth_amNarrow(ch)) {
        fmWidth_setAm(ch, true, true);
    } else if (ch->am) {
        fmWidth_setAm(ch, false, false);
        ch->bandwidth = BW_12_5;
    } else if ((ch->bandwidth & 1u) == BW_12_5) {
        ch->bandwidth = BW_25;
    } else {
        fmWidth_setAm(ch, true, false);
    }
}

/** A channel list's width byte (bits 1 and 0) into an FM channel */
static inline void fmWidth_fromList(channel_t *ch, uint8_t code)
{
    bool am = (code & 2u) != 0;
    ch->bandwidth = code & 1u;
    fmWidth_setAm(ch, am, am && (code & 1u) == 0);
}

/** @return the channel's width as a channel list has it */
static inline uint8_t fmWidth_toList(bool am, uint8_t bandwidth)
{
    if (am)
        return (bandwidth & FM_WIDTH_AM_NARROW) ? 2 : 3;
    return bandwidth & 1u;
}

/** The next (step 1) or the one before (-1) of a channel list's width */
static inline uint8_t fmWidth_listNext(uint8_t code, int step)
{
    static const uint8_t order[] = { 0, 1, 3, 2 };
    int i = 0;
    while (i < 3 && order[i] != (code & 3u))
        i++;
    return order[(i + 4 + step) % 4];
}

/** @return the width's name for a channel list's code, long or short */
static inline const char *fmWidth_name(uint8_t code, bool brief)
{
    static const char *const names[] = { "12.5 kHz", "25 kHz", "AM narrow",
                                         "AM" };
    static const char *const briefs[] = { "12.5k", "25k", "AM N", "AM" };
    return brief ? briefs[code & 3u] : names[code & 3u];
}

#ifdef __cplusplus
}
#endif

#endif /* FM_WIDTH_H */
