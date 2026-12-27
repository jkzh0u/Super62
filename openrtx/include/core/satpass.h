/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Satellites seen from a place: where one is in the sky, how fast it comes
 * closer, when it next passes; and the block of orbits that
 * scripts/rt950/mkbtf.py --satellites makes (core/satstore.h keeps one).
 */

#ifndef SATPASS_H
#define SATPASS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/sgp4.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SATS_MAX 24
#define SAT_NAME_LEN 16 /**< With the NUL */
#define SAT_CHANNELS 2

/* A channel's mode. Only FM so far */
#define SAT_MODE_NONE 0
#define SAT_MODE_FM 1

struct satChannel {
    uint32_t downHz; /**< 0: none */
    uint32_t upHz;   /**< 0: none */
    uint16_t tone;   /**< CTCSS sent up, tenths of Hz, 0 none */
    uint8_t mode;
    uint8_t flags;
};

struct satRecord {
    char name[SAT_NAME_LEN];
    uint32_t number; /**< NORAD catalogue number */
    uint32_t spare;
    struct sgp4Elements el;
    struct satChannel ch[SAT_CHANNELS];
};

/*
 * The block: this header, little endian, then count records as struct
 * satRecord lays them out (88 bytes each). The CRC-32 (IEEE) is of the
 * records.
 */
struct satsHeader {
    char magic[4]; /**< "SATS" */
    uint16_t version;
    uint16_t count;
    uint32_t size; /**< Header included */
    uint32_t crc;
    uint32_t seq; /**< The store's: the newer of its two copies */
    uint32_t spare;
};

#define SATS_VERSION 1
#define SATS_BLOCK_MAX \
    (sizeof(struct satsHeader) + SATS_MAX * sizeof(struct satRecord))

/** @return the number of satellites in a valid block, else 0. */
unsigned sats_check(const void *block, size_t room);

/** Satellite i of a block sats_check() accepted */
void sats_get(const void *block, unsigned i, struct satRecord *out);

/** The newest orbit's epoch in a valid block */
double sats_newest(const void *block);

/** A place on the ground, WGS-84 */
struct satPlace {
    float ecef[3]; /**< km */
    float sinLat, cosLat, sinLon, cosLon;
};

/** @param lat, lon: millionths of a degree. */
void satPlace_set(struct satPlace *p, int32_t lat, int32_t lon,
                  int32_t altitude_m);

struct satLook {
    float azimuth;   /**< Degrees from north, clockwise */
    float elevation; /**< Degrees */
    float range;     /**< km */
    float rangeRate; /**< km/s, positive going away */
};

/** @return false if the orbit cannot be worked out for then. */
bool satpass_look(const struct sgp4 *s, const struct sgp4Elements *e,
                  const struct satPlace *p, double unixTime,
                  struct satLook *out);

/** A downlink as heard with that range rate, to 10 Hz (the chip's step) */
uint32_t satpass_downlink(uint32_t hz, float rangeRate);

/** What to send for the satellite to hear hz, to 10 Hz */
uint32_t satpass_uplink(uint32_t hz, float rangeRate);

/*
 * The next pass (or the one going on), found a few steps at a time:
 * satpass_start(), then satpass_step() until it returns true.
 */
#define SATPASS_AHEAD 86400 /**< How far it looks, s */

struct satPass {
    double aos, los; /**< Rise and set, UTC seconds. aos 0: none found, and
                          los when to look again */
    float maxElevation;
};

struct satSearch {
    double start, t;
    double best;
    float bestEl;
    uint8_t phase;
    struct satPass pass;
};

void satpass_start(struct satSearch *q, double now);

/**
 * @param budget: positions of the orbit worked out at most (a handful more
 * may be, to finish a step).
 * @return true once done: q->pass is the answer.
 */
bool satpass_step(struct satSearch *q, const struct sgp4 *s,
                  const struct sgp4Elements *e, const struct satPlace *p,
                  int budget);

#ifdef __cplusplus
}
#endif

#endif /* SATPASS_H */
