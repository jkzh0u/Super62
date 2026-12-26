/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SSTV_H
#define SSTV_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Pictures sent as tones (SSTV): Martin, Scottie, Robot and PD, out of an FM
 * receiver's audio. A picture says itself what it is before it starts (VIS);
 * one whose start was missed is not received. It is made to fit a screen of
 * SSTV_WIDTH as it comes in, and follows the sender's clock by its sync
 * pulses, so that it doesn't lean.
 */
#define SSTV_RATE 12000 /**< Samples a second */
#define SSTV_WIDTH 240
#define SSTV_ROWS 192   /**< Of the tallest picture */

#define SSTV_TAPS 21
#define SSTV_CARRIER 120 /**< Samples in which 1900 Hz comes round */

struct sstvMode;

enum sstvState {
    SSTV_WAITING, /**< For a picture to start */
    SSTV_HEADER,  /**< Which it will be */
    SSTV_RECEIVING,
};

struct sstv {
    /* For the screen */
    volatile uint8_t state;    /**< enum sstvState */
    const char *volatile name; /**< Of the last picture's mode; NULL: none */
    volatile uint8_t row;      /**< Rows of it received */
    volatile uint8_t rows;     /**< Rows it has */
    volatile bool broken;      /**< The signal was lost before its end */
    uint16_t *picture;         /**< SSTV_ROWS rows, 5, 6 and 5 bits */

    const struct sstvMode *mode;
    float cosine[SSTV_CARRIER], sine[SSTV_CARRIER];
    float taps[SSTV_TAPS];
    float i[SSTV_TAPS], q[SSTV_TAPS];
    float lastI, lastQ;
    float slow; /**< The tone's frequency, smoothed */
    uint8_t at, turn;

    uint16_t lead;  /**< Samples of the tone before the header */
    uint16_t since; /**< The header began */
    float sum;
    uint16_t count;
    uint16_t bits;

    float t;    /**< In this group of lines, ms */
    float step; /**< A sample, ms */
    float late; /**< Of the sync pulse, to be corrected */
    float syncSum;
    uint16_t syncs, missed;
    uint16_t group;
    bool looked; /**< At this group's sync pulse */
    int16_t segment, pixel;
    float level;
    uint16_t levels;
    uint8_t line[4][SSTV_WIDTH];
    uint16_t mix[SSTV_WIDTH][3];
    uint16_t mixed;
    uint8_t mixRow;
};

/** @param picture: SSTV_WIDTH * SSTV_ROWS pixels. */
void sstv_init(struct sstv *s, uint16_t *picture);

/** Take a sample. @return true if a picture began, grew or ended. */
bool sstv_sample(struct sstv *s, float sample);

#ifdef __cplusplus
}
#endif

#endif /* SSTV_H */
