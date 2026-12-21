/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_DSTAR_VOICE_H
#define OPENRTX_DSTAR_VOICE_H

#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * D-STAR's 72 voice bits, as sent (each byte lowest bit first), to and from
 * the rows of an AMBE 3600x2400 frame as mbelib reads them (ambe_fr[4][24]:
 * C0 Golay(24,12), C1 Golay(23,12) and the PRNG, C2, C3). Voice bit k is
 * row dstarVoice_w[k], place dstarVoice_x[k] (the order DSD reads them in).
 * Checked against MMDVMHost's D-STAR interleave and FEC (tests/unit/
 * dstar_voice.cpp): a frame packed here regenerates there with no errors,
 * and the AMBE silence frame every D-STAR radio sends round-trips.
 */
static const uint8_t dstarVoice_w[72] = {
    0, 0, 3, 2, 1, 1, 0, 0, 1, 1, 0, 0, 3, 2, 1, 1, 3, 2, 1, 1, 0, 0, 3, 2,
    0, 0, 3, 2, 1, 1, 0, 0, 1, 1, 0, 0, 3, 2, 1, 1, 3, 2, 1, 1, 0, 0, 3, 2,
    0, 0, 3, 2, 1, 1, 0, 0, 1, 1, 0, 0, 3, 2, 1, 1, 3, 3, 2, 1, 0, 0, 3, 3
};
static const uint8_t dstarVoice_x[72] = {
    10, 22, 11, 9,  10, 22, 11, 23, 8,  20, 9,  21, 10, 8,  9,  21, 8,  6,
    7,  19, 8,  20, 9,  7,  6,  18, 7,  5,  6,  18, 7,  19, 4,  16, 5,  17,
    6,  4,  5,  17, 4,  2,  3,  15, 4,  16, 5,  3,  2,  14, 3,  1,  2,  14,
    3,  15, 0,  12, 1,  13, 2,  0,  1,  13, 0,  12, 10, 11, 0,  12, 1,  13
};

/**
 * An AMBE 3600x2400 frame to the 9 bytes sent.
 *
 * @param fr: the frame's rows, one bit per char.
 * @param bytes: the voice field, each byte's lowest bit sent first.
 */
static inline void dstarVoice_pack(const char fr[4][24], uint8_t bytes[9])
{
    memset(bytes, 0, 9);
    for (unsigned k = 0; k < 72; k++)
        if (fr[dstarVoice_w[k]][dstarVoice_x[k]] & 1)
            bytes[k / 8] |= (uint8_t)(1u << (k % 8));
}

/**
 * The 72 voice bits received (one per byte, in the order sent) to an AMBE
 * 3600x2400 frame.
 */
static inline void dstarVoice_unpack(const uint8_t bits[72], char fr[4][24])
{
    memset(fr, 0, 4 * 24);
    for (unsigned k = 0; k < 72; k++)
        fr[dstarVoice_w[k]][dstarVoice_x[k]] = (char)(bits[k] & 1);
}

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_DSTAR_VOICE_H */
