/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The speaker's audio taken back out of what is received. With PC12 low the
 * DAC shares the node the converter samples, so decoded speech played while
 * the next of it is received leaks into the demodulator (about -13 dB, going
 * by others' findings; not measured here). How much, and with what delay and
 * shape, is not known: an adaptive filter (normalised LMS) finds it from what
 * was sent to the DAC, and takes that out. With no leak it settles at nothing.
 */

#ifndef LEAK_CANCEL_H
#define LEAK_CANCEL_H

#include <math.h>
#include <stdint.h>
#include <string.h>

#define LEAK_REF 1024   /* Samples sent, at 8 kHz, kept: 128 ms */
#define LEAK_TAPS 32    /* At 48 kHz */
#define LEAK_AHEAD 4    /* Taps before the sample itself */
#define LEAK_UP 6
#define LEAK_PHASES 16  /* Taps of each of the DAC's filter phases */
#define LEAK_STEP 0.0005f

struct leakCancel {
    int16_t ref[LEAK_REF];
    uint32_t sent; /* Samples put in ref since the stream started */
    float w[LEAK_TAPS];
    float x[2 * LEAK_TAPS]; /* The last reference samples, twice over */
    float dc;               /* The resting level of what is received */
};

/** A new stream: nothing sent yet. What has been learnt stays. */
static inline void leak_start(struct leakCancel *l)
{
    memset(l->ref, 0, sizeof(l->ref));
    l->sent = 0;
}

/** A sample sent, at 8 kHz */
static inline void leak_sent(struct leakCancel *l, int16_t sample)
{
    l->ref[l->sent++ % LEAK_REF] = sample;
}

/** What the DAC played at its sample `at` (48 kHz), by its own filter */
static inline float leak_reference(const struct leakCancel *l,
                                   const int16_t up[][LEAK_PHASES], int32_t at)
{
    if (at < 0)
        return 0;
    const uint32_t n = (uint32_t)at / LEAK_UP;
    const int16_t *h = up[(uint32_t)at % LEAK_UP];
    int32_t v = 0;
    for (uint32_t t = 0; t < LEAK_PHASES && t <= n; t++)
        v += h[t] * l->ref[(n - t) % LEAK_REF];
    return (float)(v >> 15);
}

/**
 * Take the leak out of a block.
 *
 * @param at: the DAC's sample that was playing as data[0] was taken.
 */
__attribute__((optimize("O2"))) static inline void
leak_cancel(struct leakCancel *l, const int16_t up[][LEAK_PHASES],
            int16_t *data, size_t n, int32_t at)
{
    unsigned pos = 0; /* The oldest of x */
    float power = 0;
    for (int k = 0; k < LEAK_TAPS; k++) {
        const float v = leak_reference(l, up, at + LEAK_AHEAD - LEAK_TAPS + k);
        l->x[k] = l->x[k + LEAK_TAPS] = v;
        power += v * v;
    }
    for (size_t i = 0; i < n; i++) {
        const float v = leak_reference(l, up, at + (int32_t)i + LEAK_AHEAD);
        power += v * v - l->x[pos] * l->x[pos];
        l->x[pos] = l->x[pos + LEAK_TAPS] = v;
        pos = (pos + 1) % LEAK_TAPS;
        const float *x = &l->x[pos]; /* Oldest first */
        float y = 0;
        for (int k = 0; k < LEAK_TAPS; k++)
            y += l->w[k] * x[k];
        const float e = (float)data[i] - y;
        l->dc += (e - l->dc) * (1.0f / 4096);
        /* Nothing to learn from while next to nothing is played */
        if (power > LEAK_TAPS * 100.0f * 100.0f) {
            const float step = LEAK_STEP * (e - l->dc) / power;
            for (int k = 0; k < LEAK_TAPS; k++)
                l->w[k] += step * x[k];
        }
        data[i] = (int16_t)(e > 32767 ? 32767 : e < -32768 ? -32768 : e);
        /* Gone wrong: start over */
        if (fabsf(y) > 40000.0f)
            memset(l->w, 0, sizeof(l->w));
    }
}

#endif /* LEAK_CANCEL_H */
