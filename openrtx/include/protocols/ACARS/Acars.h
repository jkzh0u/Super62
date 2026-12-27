/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef ACARS_H
#define ACARS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The text messages between airliners and the ground ("plain old ACARS",
 * ARINC 618) on the VHF air band: MSK of 1200 and 2400 Hz at 2400 bit/s, out
 * of an AM receiver's audio. A tone of 2400 Hz is a bit like the one before,
 * 1200 Hz one that differs, so a coherent receiver reads the bits themselves.
 * Only what passes the check sum is given.
 */
#define ACARS_RATE 9600      /**< Samples a second */
#define ACARS_TEXT 221       /**< The longest text of a block, with its end */
#define ACARS_FRAME 240      /**< Mode to check sum, at most */

struct acarsMessage {
    char reg[8];   /**< Registration, without the dots before it */
    char label[3]; /**< A DEL in it is shown as 'd' */
    char mode;
    char block;    /**< 0 to 9 from an aircraft, a letter from the ground */
    bool more;     /**< Ended with ETB: the next block goes on */
    uint8_t fixed; /**< Bits put right by the check sum */
    uint8_t length;
    char text[ACARS_TEXT]; /**< With its line breaks as they were sent */
};

struct acars {
    float dc;
    float line[8][2]; /**< Mixed down, for the matched filter */
    float past[5][2]; /**< What came out of it */
    float carrier[2]; /**< Cos and sin of the carrier's phase */
    float drift;      /**< Radians a bit */
    float until;      /**< Samples to the middle of the next bit */
    float last;       /**< Of the timing detector */
    float gain;       /**< How far the clock moves to a change of tone */
    uint16_t steady;  /**< Samples since the tone last changed */
    uint32_t shift;   /**< The last 32 bits */
    uint16_t length;  /**< Of the frame, 0 while there is none */
    uint8_t mix, at, out, quarter, bits;
    bool inverted;
    uint8_t wrong; /**< Parity errors in the frame */
    uint8_t frame[ACARS_FRAME];
};

void acars_init(struct acars *a);

/** Take a sample. @return true if it ended a message, now in `msg`. */
bool acars_sample(struct acars *a, float sample, struct acarsMessage *msg);

/** @return true while a message comes in */
bool acars_receiving(const struct acars *a);

/**
 * A block from an aircraft: its text starts with a message number of four and
 * a flight of six characters.
 *
 * @return where the text goes on after those, 0 if it has none.
 */
uint8_t acars_flight(const struct acarsMessage *msg, char flight[7]);

#ifdef __cplusplus
}
#endif

#endif /* ACARS_H */
