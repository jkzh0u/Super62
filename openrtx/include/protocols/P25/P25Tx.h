/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_P25_TX_H
#define OPENRTX_P25_TX_H

#include <stdbool.h>
#include <stdint.h>
#include "protocols/P25/P25Link.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * P25 Phase 1 frames as sent, built for the receiver's tests (and a
 * transmitter to come): one dibit a symbol (01 is +3, 00 +1, 10 -1,
 * 11 -3), sync, NID and status symbols included.
 */

/** Status symbol sent: "unknown", as a subscriber unit sends */
#define P25_TX_STATUS 2

/** Encryption sync: message indicator, algorithm, key */
struct p25TxCrypt {
    uint8_t mi[9];
    uint8_t algId; /**< P25_ALG_CLEAR for none */
    uint16_t keyId;
};

/**
 * A group voice channel user link control word (LCO 0).
 *
 * @param opts: service options (0x80 emergency, 0x40 encrypted).
 */
void p25Tx_lcGroup(uint16_t tg, uint32_t src, uint8_t opts, uint8_t lc[9]);

/**
 * A unit to unit voice channel user link control word (LCO 3).
 */
void p25Tx_lcUnit(uint32_t dst, uint32_t src, uint8_t opts, uint8_t lc[9]);

/** @return the symbols written: P25_HDU_SYMBOLS */
unsigned p25Tx_hdu(uint16_t nac, uint16_t tg, uint8_t mfid,
                   const struct p25TxCrypt *crypt, uint8_t *out);

/**
 * An LDU1: nine voice frames (144 bits each, codeword order, one bit a
 * byte) and the link control.
 */
unsigned p25Tx_ldu1(uint16_t nac, const uint8_t lc[9],
                    const uint8_t voice[P25_LDU_VOICE][P25_IMBE_BITS],
                    uint8_t *out);

/** An LDU2: nine voice frames and the encryption sync */
unsigned p25Tx_ldu2(uint16_t nac, const struct p25TxCrypt *crypt,
                    const uint8_t voice[P25_LDU_VOICE][P25_IMBE_BITS],
                    uint8_t *out);

/**
 * IMBE silence: a voice frame (144 bits, codeword order, one bit a byte)
 * that plays as quiet, for a frame the speech encoder has not given in time
 * or a call sent with no speech.
 */
void p25Tx_silence(uint8_t voice[P25_IMBE_BITS]);

unsigned p25Tx_tdu(uint16_t nac, uint8_t *out);
unsigned p25Tx_tdulc(uint16_t nac, const uint8_t lc[9], uint8_t *out);

/**
 * A TSDU of 1 to 3 trunking blocks: their first 10 bytes given, the CRC
 * and the last block flag set here.
 *
 * @param out: room for 360 symbols.
 */
unsigned p25Tx_tsdu(uint16_t nac, const uint8_t (*tsbk)[P25_TSBK_BYTES],
                    unsigned n, uint8_t *out);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_P25_TX_H */
