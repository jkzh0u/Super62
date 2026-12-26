/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCAN_RESUME_H
#define SCAN_RESUME_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * What a scan does after stopping on a signal (settings.scanResume). Stored:
 * append only. The menus show them in scanResume_step()'s order.
 */
enum scanResume
{
    SCAN_RESUME_CARRIER = 0, /**< Goes on 2 s after the signal has gone */
    SCAN_RESUME_TIME,        /**< Goes on after 5 s, signal or not */
    SCAN_RESUME_STOP,        /**< Ends the scan there */
    SCAN_RESUME_CARRIER_3S,  /**< As CARRIER, 3 s */
    SCAN_RESUME_CARRIER_5S,  /**< As CARRIER, 5 s */
    SCAN_RESUME_CARRIER_10S, /**< As CARRIER, 10 s */
    SCAN_RESUME_NUM
};

/** @return the setting as it is, or CARRIER if it is none */
static inline uint8_t scanResume_valid(uint8_t v)
{
    return (v < SCAN_RESUME_NUM) ? v : (uint8_t)SCAN_RESUME_CARRIER;
}

/**
 * The next or the previous choice as the menus order them: the carrier
 * times, then Time, then Stop, and round again.
 *
 * @param v: the setting.
 * @param dir: more than 0 for the next, else the previous.
 */
static inline uint8_t scanResume_step(uint8_t v, int dir)
{
    static const uint8_t order[SCAN_RESUME_NUM] = {
        SCAN_RESUME_CARRIER,    SCAN_RESUME_CARRIER_3S,
        SCAN_RESUME_CARRIER_5S, SCAN_RESUME_CARRIER_10S,
        SCAN_RESUME_TIME,       SCAN_RESUME_STOP
    };
    unsigned i = 0;
    v = scanResume_valid(v);
    while ((i < SCAN_RESUME_NUM - 1) && (order[i] != v))
        i++;
    return order[(i + ((dir > 0) ? 1 : SCAN_RESUME_NUM - 1))
                 % SCAN_RESUME_NUM];
}

/**
 * For the carrier choices (and for Time and Stop, which do not use it): how
 * long nothing must be heard before the scan goes on, ms.
 */
static inline uint32_t scanResume_quietMs(uint8_t v)
{
    switch (v) {
        case SCAN_RESUME_CARRIER_3S:
            return 3000;
        case SCAN_RESUME_CARRIER_5S:
            return 5000;
        case SCAN_RESUME_CARRIER_10S:
            return 10000;
        default:
            return 2000;
    }
}

/** The name shown in the menus */
static inline const char *scanResume_name(uint8_t v)
{
    static const char *const names[SCAN_RESUME_NUM] = {
        "Carrier 2s", "Time",       "Stop",
        "Carrier 3s", "Carrier 5s", "Carrier 10s"
    };
    return names[scanResume_valid(v)];
}

/** A line saying what it does */
static inline const char *scanResume_help(uint8_t v)
{
    static const char *const help[SCAN_RESUME_NUM] = {
        "Waits 2 s after signal", "On after 5 seconds",
        "The scan ends there",    "Waits 3 s after signal",
        "Waits 5 s after signal", "Waits 10 s after signal"
    };
    return help[scanResume_valid(v)];
}

#ifdef __cplusplus
}
#endif

#endif /* SCAN_RESUME_H */
