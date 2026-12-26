/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FREQ_STEP_H
#define FREQ_STEP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * One tuning step (freq_steps[], core/state.h). All of them add or take the
 * step, but for the air band's 8.33 kHz: that is 25/3 kHz, not a whole
 * number of Hz, so it goes from line to line of its raster (a third of each
 * 25 kHz channel, counted from 0 Hz) and never drifts off it.
 */

/** freq_steps[]' entry for 8.33 kHz, a name for the raster more than a size */
#define FREQ_STEP_8K33 8333u

/** Line n of the 8.33 kHz raster, Hz, to the 10 Hz the radio tunes in */
static inline uint32_t freqStep_line833(uint32_t n)
{
    return (uint32_t)(((uint64_t)n * 2500u + 1u) / 3u * 10u);
}

/**
 * The frequency one step up or down.
 *
 * @param hz: from here. Off the 8.33 kHz raster, that step goes to the next
 *            line of it in the direction asked.
 * @param step: an entry of freq_steps[], Hz.
 * @param dir: +1 up, -1 down.
 * @return the frequency, 0 if it would be below 0 Hz.
 */
static inline uint32_t freqStep_next(uint32_t hz, uint32_t step, int dir)
{
    if (step != FREQ_STEP_8K33) {
        if (dir > 0)
            return hz + step;
        return (hz > step) ? hz - step : 0;
    }

    /* The nearest line; within 100 Hz (typed as 118.00833, or as 118.0083
     * where a menu takes 4 decimals) hz is on it */
    uint32_t n = (uint32_t)(((uint64_t)hz * 3u + 12500u) / 25000u);
    uint32_t line = freqStep_line833(n);
    if (dir > 0)
        return (line > hz + 100u) ? line : freqStep_line833(n + 1u);
    if (line + 100u < hz)
        return line;
    return (n > 0) ? freqStep_line833(n - 1u) : 0;
}

#ifdef __cplusplus
}
#endif

#endif /* FREQ_STEP_H */
