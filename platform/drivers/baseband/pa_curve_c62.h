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
 *
 * Again later that day, the radio in its charger: VHF
 *
 *   6 %  2.18 W    12 %  3.36 W    20 %  4.47 W
 *   9 %  2.71 W    14 %  3.75 W    26 %  5.06 W
 *
 * and UHF as wanted (1.0, 2.8 and 5.3 to 5.6 W at 435 and 440 MHz).
 *
 * With these tables (release 0.9.0), 1 / 2.5 / 5 W read:
 *
 *   145 MHz  1.67  2.46  5.02 W    435 MHz  1.06  2.53  5.25 W
 *   146 MHz  1.82  2.58  4.90 W    440 MHz  0.98  2.51  4.96 W
 *
 * VHF does not go below about 1.7 W: a duty of 0, 2 or 4 % gave 1.72, 1.71
 * and 1.77 W at 145 MHz, and at 2 % on 146 MHz the BK4819's PA bias (REG_36
 * <15:8>) at 1/4, 2/4 and 3/4 gave 1.84 W each. So the VHF 1 W point is not
 * reached by the duty here or by that bias.
 *
 * Do not turn the BK4819's PA gain (REG_36 <5:0>) down to get there: with
 * lower gain steps at 145 and 146 MHz the output was erratic (2.7 to 10 W
 * at one setting, the meter showing another band), 2026-12-26. Probably the
 * amplifier oscillates with too little drive. The gain stays as it is, and
 * 1 W on VHF is about 1.7 W.
 */
struct paPoint {
    uint16_t mW;
    uint16_t permille; /**< Of the APC PWM's period */
};

#define PA_CURVE_POINTS 3

static const struct paPoint PA_CURVE_VHF[PA_CURVE_POINTS] = {
    { 1000, 20 }, /* Reads 1.7 to 1.8 W, the floor (above) */
    { 2500, 78 },
    { 5000, 255 },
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
