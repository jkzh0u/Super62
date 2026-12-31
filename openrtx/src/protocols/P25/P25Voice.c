/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <mbelib-neo/mbelib.h>
#include "protocols/P25/P25Voice.h"

void p25Voice_crypt(uint8_t bits[P25_IMBE_BITS],
                    const uint8_t ks[P25_CRYPT_OCTETS], unsigned frame)
{
    /* Codewords c0 to c7, the first bit of each in mbelib's highest place */
    static const uint8_t len[8] = { 23, 23, 23, 23, 15, 15, 15, 7 };
    /* Static: the rtx thread calls this, and its stack is small */
    static char fr[8][23];
    static char d[88];
    static mbe_process_result result;
    unsigned k = 0;

    for (unsigned i = 0; i < 8; i++)
        for (unsigned j = 0; j < len[i]; j++, k++)
            fr[i][len[i] - 1 - j] = (char)(bits[k] & 1);

    mbe_decodeImbe7200x4400Frame((const char(*)[23])fr, d, &result);
    p25Crypt_applyFrame(ks, frame, (uint8_t *)d);
    mbe_encodeImbe7200x4400Frame(d, fr);

    k = 0;
    for (unsigned i = 0; i < 8; i++)
        for (unsigned j = 0; j < len[i]; j++, k++)
            bits[k] = (uint8_t)(fr[i][len[i] - 1 - j] & 1);
}
