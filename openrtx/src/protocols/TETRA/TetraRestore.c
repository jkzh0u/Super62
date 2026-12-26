/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <math.h>
#include <string.h>
#include "core/lows_restore.h"
#include "protocols/TETRA/TetraRestore.h"
#include "TetraRestoreFilters.h"

_Static_assert(FILTERS == TETRA_RESTORE_FILTERS, "as many as in the header");

#define SETTLE 4800        /* Samples until the corrections have settled */
#define TRY_SAMPLES 24000  /* A filter's turn, 0.5 s */
#define WAIT_SAMPLES 240000 /* With a signal in sight, until it is given up */
/* Phase error, %: a signal is below GOOD; next to none is a demodulator
 * stuck on one point, not a perfect signal */
#define FALSE_ERROR 4
#define GOOD_ERROR 38
#define LEVEL 6000.0f /* RMS given to the demodulator */

enum { SEARCH, WAIT, LOCKED };

static struct {
    struct lowsRestore lows;
    uint32_t seen; /* Since the resting level was known */
    float rms;
    float hist[FIR_TAPS];
    unsigned pos;
    uint32_t since; /* Samples in this state */
    uint8_t state;
    uint8_t filter;
    bool found;
} r;

void tetraRestore_start(void)
{
    const uint8_t filter = r.filter;
    const bool found = r.found;
    memset(&r, 0, sizeof(r));
    r.filter = filter;
    r.found = found;
}

uint8_t tetraRestore_filter(void)
{
    return r.filter;
}

void tetraRestore_setFilter(uint8_t filter)
{
    r.filter = (filter < FILTERS) ? filter : 0;
}

bool tetraRestore_found(void)
{
    return r.found;
}

/* The lows put back, then the filter for the highs */
static float correct(int16_t sample)
{
    r.hist[r.pos] = lowsRestore_sample(&r.lows, sample);
    if (++r.pos == FIR_TAPS)
        r.pos = 0;
    const float *h = FILTER[r.filter];
    const unsigned n = FIR_TAPS - r.pos;
    float s = 0;
    for (unsigned i = 0; i < n; i++)
        s += h[i] * r.hist[r.pos + i];
    for (unsigned i = n; i < FIR_TAPS; i++)
        s += h[i] * r.hist[i - n];
    return s;
}

bool tetraRestore_process(int16_t *samples, size_t n)
{
    if (lowsRestore_measure(&r.lows, samples, n))
        return false;

    const float gain = (r.rms > 1) ? LEVEL / r.rms : 1.0f;
    float power = 0;
    for (size_t i = 0; i < n; i++) {
        const float v = correct(samples[i]);
        power += v * v;
        samples[i] = lowsRestore_clip(v * gain);
    }
    const float rms = sqrtf(power / (float)n);
    /* Over some 0.25 s, whatever the blocks' size */
    r.rms += (rms - r.rms) * (r.rms == 0 ? 1.0f : (float)n / 12288);

    if (r.seen < SETTLE) {
        r.seen += n;
        return false;
    }
    return true;
}

bool tetraRestore_steer(size_t n, bool decoded, uint8_t phaseError)
{
    r.since += n;
    if (decoded) {
        r.state = LOCKED;
        r.since = 0;
        r.found = true;
        return false;
    }

    const bool sight = (phaseError >= FALSE_ERROR) && (phaseError < GOOD_ERROR);
    switch (r.state) {
        case SEARCH:
            if (r.since < TRY_SAMPLES)
                return false;
            if (sight) {
                r.state = WAIT;
                return false;
            }
            break;
        case WAIT:
            if (r.since < WAIT_SAMPLES && phaseError >= FALSE_ERROR
                && phaseError < GOOD_ERROR + 5)
                return false;
            r.state = SEARCH;
            break;
        default:
            if (r.since < WAIT_SAMPLES)
                return false;
            /* Lost: again with the filter that had it */
            r.state = SEARCH;
            r.since = 0;
            return true;
    }
    /* A demodulator settled on a wrong timing doesn't leave it by itself:
     * the next turn starts it afresh */
    r.filter = (uint8_t)((r.filter + 1) % FILTERS);
    r.since = 0;
    return true;
}
