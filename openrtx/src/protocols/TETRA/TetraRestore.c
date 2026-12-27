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
#define WAIT_SAMPLES 288000 /* With a signal in sight, until it is given up */
/* Phase error, %: a signal is below GOOD; next to none is a demodulator
 * stuck on one point, not a perfect signal */
#define FALSE_ERROR 4
#define GOOD_ERROR 38
#define LEVEL 6000.0f /* RMS given to the demodulator */

/* The bursts' level is that of the quietest of the last 1 to 2 s: windows of
 * a third of a burst, so that one lies within each */
#define WINDOW 240
#define WINDOWS_KEPT 200
#define BURST_LEVEL 3000.0f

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
    bool inverted; /* The audio is upside down */
    bool turned;   /* This signal has had its other way up */
    bool found;
    float gain;           /* The last block's */
    float quiet, quietWas; /* The least power of a window: now, before */
    uint16_t windows;
} r;

void tetraRestore_start(void)
{
    const uint8_t filter = r.filter;
    const bool found = r.found;
    const bool inverted = r.inverted;
    memset(&r, 0, sizeof(r));
    r.inverted = inverted;
    r.filter = filter;
    r.found = found;
}

uint8_t tetraRestore_filter(void)
{
    return (uint8_t)(r.filter + (r.inverted ? FILTERS : 0));
}

void tetraRestore_setFilter(uint8_t filter)
{
    if (filter >= 2 * FILTERS)
        filter = 0;
    r.filter = filter % FILTERS;
    r.inverted = filter >= FILTERS;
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
        samples[i] = lowsRestore_clip(r.inverted ? -v * gain : v * gain);
    }
    r.gain = gain;
    const float rms = sqrtf(power / (float)n);
    /* Over some 0.25 s, whatever the blocks' size */
    r.rms += (rms - r.rms) * (r.rms == 0 ? 1.0f : (float)n / 12288);

    if (r.seen < SETTLE) {
        r.seen += n;
        return false;
    }
    return true;
}

void tetraRestore_forBursts(int16_t *samples, size_t n)
{
    for (size_t i = 0; i + WINDOW <= n; i += WINDOW) {
        float sum = 0, power = 0;
        for (size_t k = i; k < i + WINDOW; k++) {
            const float v = samples[k];
            sum += v;
            power += v * v;
        }
        /* Without the carrier's offset; as it was before the gain */
        power = (power - sum * sum / WINDOW) / WINDOW / (r.gain * r.gain);
        if (power >= 1 && (r.quiet == 0 || power < r.quiet))
            r.quiet = power;
        if (++r.windows >= WINDOWS_KEPT) {
            r.windows = 0;
            r.quietWas = r.quiet;
            r.quiet = 0;
        }
    }
    float least = r.quiet;
    if (least == 0 || (r.quietWas != 0 && r.quietWas < least))
        least = r.quietWas;
    if (least == 0)
        return;
    const float gain = BURST_LEVEL / sqrtf(least) / r.gain;
    for (size_t i = 0; i < n; i++)
        samples[i] = lowsRestore_clip((float)samples[i] * gain);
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
    /* A signal in sight that decodes nothing may be upside down, which the
     * phase error doesn't show and the demodulator finds only where the
     * synchronisation bursts are many: the other way up, half way through
     * its wait */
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
                && phaseError < GOOD_ERROR + 5) {
                if (r.since < WAIT_SAMPLES / 2 || r.turned)
                    return false;
                r.inverted = !r.inverted;
                r.turned = true;
                return true;
            }
            r.state = SEARCH;
            r.turned = false;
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
