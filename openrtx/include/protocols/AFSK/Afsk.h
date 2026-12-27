/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AFSK_H
#define AFSK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Two tones of audio as FM receivers give it, for packet radio (Aprs.h) and
 * the headers of weather alerts (Same.h): how strong each was over the last
 * bit, and a bit clock that follows the changes.
 */
#define AFSK_RATE 12000 /**< Samples a second */
#define AFSK_DOWN 4     /**< Of 48 kHz: the mean of so many */
#define AFSK_WINDOW 23  /**< The longest bit, in samples */

struct afskTone {
    float c, s;   /**< The oscillator */
    float dc, ds; /**< Its turn in a sample */
    float i[AFSK_WINDOW], q[AFSK_WINDOW];
    float sumI, sumQ;
};

struct afsk {
    struct afskTone mark, space;
    uint8_t window, at;
};

/** @param window: samples in a bit, at most AFSK_WINDOW */
void afsk_init(struct afsk *a, float markHz, float spaceHz, uint8_t window);

/** Take a sample. @param mark, space: the strength of each tone. */
void afsk_sample(struct afsk *a, float sample, float *mark, float *space);

struct afskClock {
    int32_t phase; /**< Bits change at 0, and are read where it wraps */
    uint32_t step;
    uint8_t level;
};

void afskClock_init(struct afskClock *c, float baud);

/** @return the bit, when it is time to read one, else -1 */
int afskClock_sample(struct afskClock *c, uint8_t level);

#ifdef __cplusplus
}
#endif

#endif /* AFSK_H */
