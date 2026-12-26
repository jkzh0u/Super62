/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef POCSAG_H
#define POCSAG_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Pager messages (POCSAG, ITU-R M.584) at 512, 1200 and 2400 baud, whichever
 * comes and either way up, out of an FM receiver's audio as lows_restore.h
 * leaves it: with the lows down to its two high-passes of 15 Hz. What those
 * take off the longer runs of equal bits is put back here from the bits read.
 */
#define POCSAG_RATE 24000 /**< Samples a second */
#define POCSAG_TEXT 120   /**< The longest text kept, with its end */
#define POCSAG_SPEEDS 3
#define POCSAG_WINDOW 47  /**< The longest bit, in samples */

enum pocsagKind {
    POCSAG_TONE, /**< An address alone: the pager beeps */
    POCSAG_NUMBER,
    POCSAG_LETTERS,
};

struct pocsagPage {
    uint32_t address; /**< Of the pager, up to 2097151 */
    uint16_t baud;
    uint8_t function; /**< 0 to 3 */
    uint8_t kind;     /**< enum pocsagKind */
    bool cut;         /**< Its end was not received, or is too long */
    char text[POCSAG_TEXT];
};

/** One speed's receiver */
struct pocsagSpeed {
    float sum;          /**< Of the last bit's samples */
    float size;         /**< Of a bit's level */
    float lost1, lost2; /**< To the two high-passes */
    int32_t phase;      /**< Bits change at 0, and are read where it wraps */
    uint32_t step;
    uint8_t window;
    uint8_t level;
    uint32_t shift; /**< The last 32 bits */
    bool synced;
    bool inverted;
    uint8_t bits; /**< Received of the codeword */
    uint8_t word; /**< Of the batch: 16 is the next sync */
    /* The message in progress: its address and 20 bits for each codeword */
    bool open, damaged;
    uint32_t address;
    uint8_t function;
    uint16_t length; /**< Bits */
    uint8_t data[(POCSAG_TEXT * 7 + 7) / 8];
};

struct pocsag {
    float last[POCSAG_WINDOW + 1];
    uint8_t at;
    struct pocsagSpeed speed[POCSAG_SPEEDS];
};

void pocsag_init(struct pocsag *p);

/** Take a sample. @return true if it ended a message, now in `page`. */
bool pocsag_sample(struct pocsag *p, float sample, struct pocsagPage *page);

/** @return true while the codewords of a transmission come in */
bool pocsag_receiving(const struct pocsag *p);

/**
 * Correct up to two wrong bits of a codeword.
 *
 * @return false if there are more.
 */
bool pocsag_correct(uint32_t *word);

#ifdef __cplusplus
}
#endif

#endif /* POCSAG_H */
