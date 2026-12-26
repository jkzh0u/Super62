/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRS_H
#define APRS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "protocols/AFSK/Afsk.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * APRS: positions, messages and weather that amateur stations send as AX.25
 * packets at 1200 baud (APRS Protocol Reference 1.0.1).
 */
#define APRS_FRAME 332 /**< The longest: 10 addresses, 256 of text */
#define APRS_SLICERS 3 /**< Of the same audio, for tones not alike */
#define APRS_TEXT 64

enum aprsKind {
    APRS_OTHER,
    APRS_POSITION,
    APRS_OBJECT, /**< Something at a place, told by another station */
    APRS_STATUS,
    APRS_MESSAGE,
    APRS_WEATHER,
};

struct aprsPacket {
    char call[10];        /**< Who, or the object's name */
    char via[10];         /**< The digipeater heard, or empty: heard directly */
    uint8_t kind;         /**< enum aprsKind */
    bool located;
    bool moving;          /**< Speed and course are known */
    bool measured;        /**< The temperature is known */
    int32_t latitude;     /**< Millionths of a degree */
    int32_t longitude;
    uint16_t speed;       /**< km/h; the wind's from a weather station */
    uint16_t course;      /**< Degrees */
    int16_t celsius;
    char symbol[2];       /**< Its table and code */
    char text[APRS_TEXT]; /**< The comment, status or message */
    char to[10];          /**< Whom a message is for */
};

struct aprs {
    struct afsk tones;
    uint32_t now;    /* Samples */
    uint32_t lastAt; /* The packet before, to drop its copies */
    uint16_t lastCrc;
    bool any;
    struct aprsSlicer {
        struct afskClock clock;
        uint8_t level;
        uint8_t bits;  /* The last 8 */
        uint8_t ones;
        uint8_t count; /* Of the byte being put together */
        uint8_t byte;
        bool inside;
        uint16_t length;
        uint8_t frame[APRS_FRAME];
    } slicer[APRS_SLICERS];
};

void aprs_init(struct aprs *a);

/** Take a sample at AFSK_RATE. @return true for a new packet, in `p`. */
bool aprs_sample(struct aprs *a, float sample, struct aprsPacket *p);

/** Read an AX.25 frame, without its checksum. @return false if it is not
 * APRS. */
bool aprs_parse(const uint8_t *frame, size_t length, struct aprsPacket *p);

/** @return what a symbol stands for, NULL for those not named here */
const char *aprs_symbol(const char symbol[2]);

/**
 * How far and which way from one place to another, in millionths of a degree.
 *
 * @param bearing: degrees from north, clockwise; may be NULL.
 * @return metres
 */
uint32_t aprs_distance(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2,
                       uint16_t *bearing);

#ifdef __cplusplus
}
#endif

#endif /* APRS_H */
