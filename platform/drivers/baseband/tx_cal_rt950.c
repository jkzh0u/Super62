/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "tx_cal_rt950.h"

/*
 * The sector, by offset:
 *
 *   0x000  three levels, high first, of four curves of 16 bytes: from 400 MHz
 *          by 10, from 130 MHz by 3, from 200 MHz by 5, from 350 MHz by 5
 *   0x0E0  0xFF in a sector that was never written
 *   0x190  the same three levels below 64 MHz, 16 bytes each: from 15 MHz by 5
 *   0x211  level of CTCSS, then of DCS
 *   0x21B  0xA0 if the two bytes after it correct the crystal
 *   0x230  three ranges the radio may transmit in, 5 bytes each: 1 if it is
 *          open, then its ends in MHz, each as two bytes of BCD
 *   0x240  the fourth
 */
#define BLANK 0x0E0
#define CURVES_HF 0x190
#define TONES 0x211
#define TRIM 0x21B
#define TRIM_VALID 0xA0
#define RANGES 0x230

#define MHZ 1000000u
#define KHZ 1000u

/* 10 and 6 m, 2 m with its neighbours, 1.25 m, and 70 cm with its own */
static const struct {
    uint32_t from, to;
} bands[] = {
    { 28000 * KHZ, 29700 * KHZ }, { 50 * MHZ, 54 * MHZ },
    { 136 * MHZ, 174 * MHZ },     { 220 * MHZ, 225 * MHZ },
    { 400 * MHZ, 480 * MHZ },
};

/* 25 kHz to each side of them. 121.5 and 243 MHz are in no band above */
#define DISTRESS_FROM (406000 * KHZ - 25 * KHZ)
#define DISTRESS_TO (406100 * KHZ + 25 * KHZ)

bool txCal_inBand(uint32_t hz)
{
    for (size_t i = 0; i < sizeof(bands) / sizeof(bands[0]); i++) {
        if (hz >= bands[i].from && hz <= bands[i].to)
            return hz < DISTRESS_FROM || hz > DISTRESS_TO;
    }
    return false;
}

enum txLevel txCal_level(uint32_t mW)
{
    return (mW >= 4000) ? TX_HIGH : (mW >= 2000) ? TX_MID : TX_LOW;
}

/** Read twice: a wrong bit here is a wrong power. @return false if unequal */
static bool readSure(txCalRead read, uint32_t offset, void *data, size_t len)
{
    uint8_t again[16];
    if (len > sizeof(again))
        return false;
    return read(TX_CAL_BASE + offset, data, len)
        && read(TX_CAL_BASE + offset, again, len)
        && memcmp(data, again, len) == 0;
}

/** Two bytes of BCD. @return 0xFFFF if they are not */
static uint16_t bcd(const uint8_t *b)
{
    uint16_t v = 0;
    for (int i = 0; i < 2; i++) {
        if ((b[i] >> 4) > 9 || (b[i] & 15) > 9)
            return 0xFFFF;
        v = (uint16_t)(v * 100 + (b[i] >> 4) * 10 + (b[i] & 15));
    }
    return v;
}

/** Is it in a range the factory opened? */
static bool opened(txCalRead read, uint32_t hz)
{
    static const uint16_t at[] = { RANGES, RANGES + 5, RANGES + 10, 0x240 };
    bool in = false;
    for (size_t i = 0; i < sizeof(at) / sizeof(at[0]); i++) {
        uint8_t r[5];
        if (!readSure(read, at[i], r, sizeof(r)))
            return false;
        if (r[0] != 1)
            continue;
        const uint16_t from = bcd(&r[1]), to = bcd(&r[3]);
        if (from == 0xFFFF || to == 0xFFFF || from >= to)
            return false; /* None of it can be believed */
        in = in || (hz >= from * MHZ && hz < to * MHZ);
    }
    return in;
}

/* 20 parts in a million: no crystal of these is further off */
#define TRIM_MAX 871

/** @return false if what is there can't be a correction */
static bool trimRead(txCalRead read, int16_t *trim)
{
    uint8_t b[3];
    *trim = 0;
    if (!readSure(read, TRIM, b, sizeof(b)))
        return false;
    if (b[0] != TRIM_VALID)
        return true; /* None */
    const int16_t k = (int16_t)(b[1] | b[2] << 8);
    if (k < -TRIM_MAX || k > TRIM_MAX)
        return false;
    *trim = k;
    return true;
}

enum txRefusal txCal_get(txCalRead read, uint32_t hz, enum txLevel level,
                         struct txCal *out)
{
    if (hz >= DISTRESS_FROM && hz <= DISTRESS_TO)
        return TX_EMERGENCY;
    if (!txCal_inBand(hz))
        return TX_OUT_OF_BAND;

    uint8_t blank;
    if (!readSure(read, BLANK, &blank, 1) || blank == 0xFF)
        return TX_NO_CAL;

    /* The ranges say nothing of the bands below 64 MHz */
    const unsigned mhz = hz / MHZ;
    if (mhz >= 64 && !opened(read, hz))
        return TX_NOT_ENABLED;

    uint32_t first, step = 0x40;
    if (mhz < 64) {
        first = CURVES_HF + (mhz - 15) / 5;
        step = 0x10;
    } else if (mhz < 200) {
        first = 0x10 + (mhz - 130) / 3;
    } else if (mhz < 300) {
        first = 0x20 + (mhz - 200) / 5;
        /* More drive makes heat there, not power */
        level = TX_LOW;
    } else {
        first = (mhz - 400) / 10;
    }

    /* All three levels, to see that they make sense together */
    uint8_t drive[3];
    for (unsigned i = 0; i < 3; i++) {
        if (!readSure(read, first + i * step, &drive[i], 1) || drive[i] == 0
            || drive[i] == 0xFF)
            return TX_NO_CAL;
    }
    if (drive[TX_LOW] >= drive[TX_HIGH])
        return TX_NO_CAL;

    int16_t trim;
    if (!trimRead(read, &trim))
        return TX_NO_CAL;

    uint8_t tones[2];
    if (!readSure(read, TONES, tones, sizeof(tones)) || tones[0] > 0x7F
        || tones[1] > 0x7F)
        return TX_NO_CAL;

    out->drive = drive[level];
    out->ctcss = tones[0];
    out->dcs = tones[1];
    out->level = level;
    return TX_ALLOWED;
}

int16_t txCal_trim(txCalRead read)
{
    uint8_t blank;
    int16_t trim;
    if (!readSure(read, BLANK, &blank, 1) || blank == 0xFF
        || !trimRead(read, &trim))
        return 0;
    return trim;
}

uint32_t txCal_steps(uint32_t hz, int16_t trim)
{
    const uint32_t steps = (hz + 5) / 10;
    return (uint32_t)((int64_t)steps + (int64_t)(steps / 100) * trim / 435500);
}
