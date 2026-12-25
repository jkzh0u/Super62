/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <math.h>
#include <string.h>
#include "protocols/TETRA/TetraRestore.h"
#include "TetraRestoreFilters.h"

_Static_assert(FILTERS == TETRA_RESTORE_FILTERS, "as many as in the header");

#define SETTLE_DC 4800     /* Samples the resting level is measured over */
#define SETTLE 9600        /* ... and until the corrections have settled */
#define TRY_SAMPLES 24000  /* A filter's turn, 0.5 s */
#define WAIT_SAMPLES 240000 /* With a signal in sight, until it is given up */
/* Phase error, %: a signal is below GOOD; next to none is a demodulator
 * stuck on one point, not a perfect signal */
#define FALSE_ERROR 4
#define GOOD_ERROR 38
#define LEVEL 6000.0f /* RMS given to the demodulator */

enum { SEARCH, WAIT, LOCKED };

static struct {
    uint32_t seen;
    float dcSum, dc, rms;
    float x1, y1, x2, y2; /* The lows' two filters */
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

/* The two coupling high-passes undone: their poles moved from 450 and 220 Hz
 * to 15 Hz (bilinear, 48 kHz); then the filter for the highs */
static float correct(float x)
{
    /* (1 - w) / (1 + w), w = pi 15 / 48000 */
    const float P = 0.9980384f;
    /* (1 + v) / (1 + w), (v - 1) / (1 + w), v = pi 450 / 48000 */
    const float A0 = 1.0284432f, A1 = -0.9695952f;
    /* v = pi 220 / 48000 */
    const float B0 = 1.0134054f, B1 = -0.9846330f;
    const float y = A0 * x + A1 * r.x1 + P * r.y1;
    r.x1 = x;
    r.y1 = y;
    const float z = B0 * y + B1 * r.x2 + P * r.y2;
    r.x2 = y;
    r.y2 = z;

    r.hist[r.pos] = z;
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
    /* The lows' correction lifts a wrong resting level 440 times over: right
     * from the start, or not started */
    if (r.seen < SETTLE_DC) {
        for (size_t i = 0; i < n; i++)
            r.dcSum += samples[i];
        r.seen += n;
        r.dc = r.dcSum / (float)r.seen;
        return false;
    }

    const float gain = (r.rms > 1) ? LEVEL / r.rms : 1.0f;
    float power = 0;
    for (size_t i = 0; i < n; i++) {
        r.dc += ((float)samples[i] - r.dc) * (1.0f / 4096);
        const float v = correct((float)samples[i] - r.dc);
        power += v * v;
        const float out = v * gain;
        samples[i] = (int16_t)(out > 32767  ? 32767
                             : out < -32768 ? -32768
                                            : out);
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
