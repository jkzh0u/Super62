/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FM_PRIVACY_H
#define FM_PRIVACY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The FM voice scrambler (settings.fmScrambler): the BK4819's frequency
 * inversion, whose carrier is one of FM_SCRAMBLER_CODES frequencies. Code 0
 * is off. Not secure: anyone with a scrambler of the same kind and the same
 * code hears the call.
 */
#define FM_SCRAMBLER_CODES 10

/**
 * The inversion frequency of a scrambler code, as the BK4819 makes it:
 * REG_71 = 0x68DC + (code - 1) * 1032, in units of 0.0954 Hz (about 2560 Hz
 * for code 1, 98.4 Hz more for each next code).
 *
 * @param code: scrambler code, 1 to FM_SCRAMBLER_CODES.
 * @return the frequency, Hz, rounded; 0 for a code that is not one.
 */
static inline uint16_t fmScrambler_hz(uint8_t code)
{
    if (code == 0 || code > FM_SCRAMBLER_CODES)
        return 0;
    uint32_t reg = 0x68DCu + (uint32_t)(code - 1) * 1032u;
    return (uint16_t)((reg * 100000u + 524288u) / 1048576u);
}

#ifdef __cplusplus
}
#endif

#endif /* FM_PRIVACY_H */
