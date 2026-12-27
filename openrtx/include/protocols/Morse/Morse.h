/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MORSE_H
#define MORSE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The call sign a repeater sends as Morse tones in its FM audio: a tone of
 * 400 to 1200 Hz that is not known beforehand, at 10 to 30 words a minute.
 *
 * A bank of Goertzel filters looks at 10 ms of audio at a time. A tone that
 * stands out for 30 ms is followed: its marks and spaces are kept as lengths,
 * and read once it has been silent for 1.5 s, when the length of a dot is
 * known from all of them. Only what looks like a call sign comes out: better
 * nothing than something wrong.
 */
#define MORSE_RATE 6000
#define MORSE_FRAME 60  /**< Samples in one look: 10 ms */
#define MORSE_BINS 17   /**< 400 to 1200 Hz, every 50 */
#define MORSE_RUNS 240  /**< Marks and spaces of one transmission */
#define MORSE_ID_MAX 12 /**< With the zero */

struct morse {
    float s1[MORSE_BINS], s2[MORSE_BINS]; /* The filters */
    float energy, dc, level;
    uint8_t n;       /* Samples of the frame */
    uint8_t tone;    /* Its bin while followed */
    uint8_t cand;    /* The bin standing out, not followed yet */
    uint8_t streak;  /* For how many frames */
    uint8_t other;   /* Frames of another tone while this one is silent */
    uint8_t flags;   /* Followed, mark, and what waits to change it */
    uint8_t count;   /* Runs kept; the first is a mark */
    uint8_t runs[MORSE_RUNS];
    char last[MORSE_ID_MAX]; /* A word heard once */
};

void morse_init(struct morse *m);

/**
 * Feed audio at MORSE_RATE.
 *
 * @param id: a call sign, MORSE_ID_MAX bytes, written when one is read.
 * @return true if one was.
 */
bool morse_feed(struct morse *m, const int16_t *samples, size_t n, char *id);

/** The audio ends here: read what there is, as morse_feed() */
bool morse_flush(struct morse *m, char *id);

#ifdef __cplusplus
}
#endif

#endif /* MORSE_H */
