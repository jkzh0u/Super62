/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * AM receive: the BK4819's front end gain, set by us instead of by its own
 * AGC, which is made for FM. In AM the strength is the audio: a strong signal
 * that fills the receiver is distorted, and a gain that follows the voice
 * flattens it. This keeps the signal at one level: down at once when it is
 * too strong, up slowly and only after a pause.
 */

#ifndef AM_AGC_H
#define AM_AGC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The strongest the chip should read with its gain as set, dBm */
#define AM_AGC_TARGET_DBM (-89)
/* Room under the target before the gain goes up a step, dB */
#define AM_AGC_ROOM_DB 8
/* How long the signal must have been that low first, ms */
#define AM_AGC_HOLD_MS 400

/** One gain of the front end */
struct amAgcGain {
    uint16_t reg; /**< REG_13: LNA short <9:8>, LNA <7:5>, mixer <4:3>,
                       PGA <2:0> */
    int8_t db;    /**< Its gain, dB, 0 the most there is */
};

/** The gains, from the one bk4819_init() sets (the most used) down. The
 *  last stages first: turning the first ones down costs sensitivity */
static const struct amAgcGain amAgcGains[] = {
    { 0x3be, -7 },  { 0x3bd, -10 }, { 0x3bc, -13 }, { 0x39c, -15 },
    { 0x37c, -18 }, { 0x35c, -23 }, { 0x354, -26 }, { 0x353, -32 },
    { 0x333, -37 }, { 0x32b, -40 }, { 0x30b, -45 }, { 0x253, -51 },
    { 0x233, -56 }, { 0x22b, -59 }, { 0x20b, -64 }, { 0x10b, -69 },
    { 0x00b, -73 }, { 0x00a, -79 },
};
#define AM_AGC_GAINS (sizeof(amAgcGains) / sizeof(amAgcGains[0]))

struct amAgc {
    uint8_t at;     /**< The gain in use, in amAgcGains */
    bool low;       /**< The signal has room for more gain... */
    int64_t lowAt;  /**< ...since then, ms */
};

/** Start at the most gain */
static inline void amAgc_start(struct amAgc *a)
{
    a->at = 0;
    a->low = false;
    a->lowAt = 0;
}

/**
 * A reading of the signal strength.
 *
 * @param a: the state; `at` is the gain to set after this.
 * @param raw: what the chip read, dBm, with the gain in use.
 * @param now: ms.
 * @return the strength at the antenna, dBm: as read with the most gain.
 */
static inline int32_t amAgc_step(struct amAgc *a, int32_t raw, int64_t now)
{
    int32_t real = raw + amAgcGains[0].db - amAgcGains[a->at].db;

    if (raw > AM_AGC_TARGET_DBM) {
        /* Too strong: the first gain that brings it under the target */
        while (a->at + 1u < AM_AGC_GAINS
               && real + amAgcGains[a->at].db - amAgcGains[0].db
                          > AM_AGC_TARGET_DBM)
            a->at++;
        a->low = false;
    } else if (a->at == 0 || raw > AM_AGC_TARGET_DBM - AM_AGC_ROOM_DB) {
        a->low = false;
    } else if (!a->low) {
        a->low = true;
        a->lowAt = now;
    } else if (now - a->lowAt >= AM_AGC_HOLD_MS) {
        a->at--;
    }
    return real;
}

#ifdef __cplusplus
}
#endif

#endif /* AM_AGC_H */
