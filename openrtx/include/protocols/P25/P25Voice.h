/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_P25_VOICE_H
#define OPENRTX_P25_VOICE_H

#include <stdint.h>
#include "protocols/P25/P25Crypt.h"
#include "protocols/P25/P25Link.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Encrypt (or decrypt, the same) a coded IMBE frame without bit errors: the
 * cipher covers the 88 bits under the FEC, so the frame is decoded, XORed
 * and coded again. Needs mbelib-neo. One thread at a time.
 *
 * @param bits: 144 bits, one a byte, codewords c0 to c7 in the order sent,
 * changed in place.
 * @param ks: the superframe keystream from p25Crypt_keystream().
 * @param frame: the frame in the superframe, 0 to 17.
 */
void p25Voice_crypt(uint8_t bits[P25_IMBE_BITS],
                    const uint8_t ks[P25_CRYPT_OCTETS], unsigned frame);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_P25_VOICE_H */
