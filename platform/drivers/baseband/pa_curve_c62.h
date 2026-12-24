/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PA_CURVE_C62_H
#define PA_CURVE_C62_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The duty cycle of the C62's APC voltage for a transmit power, a curve for
 * each power amplifier. Measured by a tester on one radio, into a dummy load
 * with a full battery (8.4 V), issue #6, 2026-12-24:
 *
 *   duty    145 MHz   435 MHz
 *   26 %    5.05 W    0.08 W
 *   42 %    6.31 W    1.98 W
 *   60 %    6.69 W    5.22 W
 *
 * The points of the tables come from these with the output voltage (the
 * square root of the power) as a straight line between two readings; powers
 * between two points of a table are rare. Battery voltage is not used.
 */
struct paPoint {
    uint16_t mW;
    uint16_t permille; /**< Of the APC PWM's period */
};

#define PA_CURVE_POINTS 3

static const struct paPoint PA_CURVE_VHF[PA_CURVE_POINTS] = {
    { 1000, 160 }, /* A guess: nothing measured below 26 % */
    { 2500, 200 }, /* A guess */
    { 5000, 260 },
};

static const struct paPoint PA_CURVE_UHF[PA_CURVE_POINTS] = {
    { 1000, 362 },
    { 2500, 456 },
    { 5000, 600 },
};

/**
 * @param vhf: the VHF amplifier, else the UHF one.
 * @param mW: power asked for; held to the 1 to 5 W of the curve.
 * @return duty cycle of the APC PWM, 1/1000.
 */
static inline uint32_t paCurve_permille(bool vhf, uint32_t mW)
{
    const struct paPoint *p = vhf ? PA_CURVE_VHF : PA_CURVE_UHF;
    if (mW <= p[0].mW)
        return p[0].permille;
    for (size_t i = 1; i < PA_CURVE_POINTS; i++) {
        if (mW <= p[i].mW) {
            uint32_t span = p[i].mW - p[i - 1].mW;
            uint32_t rise = p[i].permille - p[i - 1].permille;
            return p[i - 1].permille + rise * (mW - p[i - 1].mW) / span;
        }
    }
    return p[PA_CURVE_POINTS - 1].permille;
}

#endif /* PA_CURVE_C62_H */
