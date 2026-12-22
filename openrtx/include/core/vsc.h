/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef VSC_H
#define VSC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Voice squelch (VSC): tells speech from carriers, tones, data bursts and
 * noise in the received FM audio, 8 kHz, 16 bit. Integer only.
 *
 * The audio is cut into 20 ms blocks, each with its level (mean absolute
 * value) and its zero crossing rate. Over the last VSC_WINDOW blocks speech
 * shows as several blocks with a level, whose levels move fast from block to
 * block (syllables and pauses), at a zero crossing rate of voiced sound.
 * A steady tone, a carrier, CTCSS and data bursts have a steady level, noise
 * a steady level and a high rate. After speech the detector stays open for
 * VSC_HANG_BLOCKS blocks, so words are not cut.
 */

#define VSC_RATE 8000
#define VSC_BLOCK 160       /* 20 ms */
#define VSC_WINDOW 8        /* blocks judged together: 160 ms */
#define VSC_HANG_BLOCKS 20  /* 400 ms */

struct vsc {
    int32_t dc;               /* DC level, <<6 */
    int16_t prev;             /* previous sample, DC removed */
    uint16_t fill;            /* samples in the block */
    uint32_t sum;             /* sum of |sample| in the block */
    uint16_t crossings;       /* zero crossings in the block */
    uint16_t level[VSC_WINDOW];
    uint16_t cross[VSC_WINDOW];
    uint8_t pos;              /* ring position in level[] and cross[] */
    uint8_t blocks;           /* blocks seen, up to VSC_WINDOW */
    uint8_t hang;             /* blocks left of the hang time */
    bool open;
};

/** Start from silence, closed. */
void vsc_init(struct vsc *v);

/**
 * Feed audio.
 *
 * @param v: detector.
 * @param samples: 16 bit samples at VSC_RATE.
 * @param n: number of samples.
 * @return true if speech is heard (the squelch is open).
 */
bool vsc_feed(struct vsc *v, const int16_t *samples, size_t n);

/** @return true if speech is heard now. */
static inline bool vsc_isOpen(const struct vsc *v)
{
    return v->open;
}

#ifdef __cplusplus
}
#endif

#endif /* VSC_H */
