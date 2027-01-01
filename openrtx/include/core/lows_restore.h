/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef LOWS_RESTORE_H
#define LOWS_RESTORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The lows that two coupling high-passes (450 and 220 Hz, the RT-950 Pro's
 * board) took off the discriminator's output, put back: their poles moved
 * down to 15 Hz (bilinear, 48 kHz). The digital modes don't decode without.
 *
 * It lifts a wrong resting level 440 times over, so that is measured first:
 * right from the start, or not started.
 */
#define LOWS_SETTLE 4800 /* Samples the resting level is measured over */

struct lowsRestore {
    uint32_t seen; /* Samples measured, up to LOWS_SETTLE */
    float dcSum, dc;
    float x1, y1, x2, y2; /* The two filters */
};

/** Measure the resting level. @return false once it is known. */
static inline bool lowsRestore_measure(struct lowsRestore *l,
                                       const int16_t *samples, size_t n)
{
    if (l->seen >= LOWS_SETTLE)
        return false;
    for (size_t i = 0; i < n; i++)
        l->dcSum += samples[i];
    l->seen += n;
    l->dc = l->dcSum / (float)l->seen;
    return true;
}

/** A sample corrected */
static inline float lowsRestore_sample(struct lowsRestore *l, int16_t sample)
{
    /* (1 - w) / (1 + w), w = pi 15 / 48000 */
    const float P = 0.9980384f;
    /* (1 + v) / (1 + w), (v - 1) / (1 + w), v = pi 450 / 48000 */
    const float A0 = 1.0284432f, A1 = -0.9695952f;
    /* v = pi 220 / 48000 */
    const float B0 = 1.0134054f, B1 = -0.9846330f;

    l->dc += ((float)sample - l->dc) * (1.0f / 4096);
    const float x = (float)sample - l->dc;
    const float y = A0 * x + A1 * l->x1 + P * l->y1;
    l->x1 = x;
    l->y1 = y;
    const float z = B0 * y + B1 * l->x2 + P * l->y2;
    l->x2 = y;
    l->y2 = z;
    return z;
}

/** A corrected sample, within 16 bits */
static inline int16_t lowsRestore_clip(float v)
{
    return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

/** The same at 24 kHz, for M17's samples */
static inline float lowsRestore_sample24(struct lowsRestore *l, int16_t sample)
{
    const float P = 0.9960807f;
    const float A0 = 1.0568298f, A1 = -0.9392509f;
    const float B0 = 1.0267819f, B1 = -0.9692988f;

    l->dc += ((float)sample - l->dc) * (1.0f / 4096);
    const float x = (float)sample - l->dc;
    const float y = A0 * x + A1 * l->x1 + P * l->y1;
    l->x1 = x;
    l->y1 = y;
    const float z = B0 * y + B1 * l->x2 + P * l->y2;
    l->x2 = y;
    l->y2 = z;
    return z;
}

/**
 * Correct a block of samples, once the resting level is known. Halved: room
 * for the noise while there is no signal.
 *
 * @return false while it is not: nothing to decode yet.
 */
static inline bool lowsRestore_block(struct lowsRestore *l, int16_t *samples,
                                     size_t n)
{
    if (lowsRestore_measure(l, samples, n))
        return false;
    for (size_t i = 0; i < n; i++)
        samples[i] =
            lowsRestore_clip(lowsRestore_sample(l, samples[i]) * 0.5f);
    return true;
}

#endif /* LOWS_RESTORE_H */
