/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_DPMR_CODING_H
#define OPENRTX_DPMR_CODING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * dPMR's channel coding and field layouts: ETSI TS 102 490 V1.9.1 (dPMR446)
 * and TS 102 658 V2.6.1 (Modes 1 to 3), which agree here. 4FSK at 2400
 * symbols/s, dibits as NXDN's (01 +3, 00 +1, 10 -1, 11 -3). Bits are one
 * per byte, the first sent first.
 *
 *  Header  P(>=72) FS1(48) HI0(120) CC(24) HI1(120)    HI1 repeats HI0
 *  Superframe of 4 frames, 384 bits (80 ms) each:
 *    1  FS2(24) CCH(72) TCH(72) x 4    FN 0, called ID, upper 12 bits
 *    2  CC (24) CCH(72) TCH(72) x 4    FN 1, called ID, lower 12 bits
 *    3  FS2(24) CCH(72) TCH(72) x 4    FN 2, own ID, upper 12 bits
 *    4  CC (24) CCH(72) TCH(72) x 4    FN 3, own ID, lower 12 bits
 *  End     FS3(24) END(72)
 *
 * A block is sent as: CRC added, each byte in a Hamming(12,8) word, the
 * words interleaved, then whitened by x^9 + x^5 + 1 from all ones. The CRCs
 * start at 0: the standards do not say, two recordings of real systems do.
 *
 * The encoders are for the tests, and for transmitting.
 */

#define DPMR_FRAME_BITS 384
#define DPMR_SYNC_BITS 24   /**< FS2, FS3 and the channel code */
#define DPMR_FS1_BITS 48
#define DPMR_CCH_AT 24      /**< Of a payload frame */
#define DPMR_CCH_BITS 72
#define DPMR_TCH_AT 96      /**< Of a payload frame */
#define DPMR_TCH_BITS 72    /**< One 20 ms vocoder frame */
#define DPMR_TCH_FRAMES 4   /**< In a payload frame */
#define DPMR_HI_BITS 120
#define DPMR_END_BITS 72
#define DPMR_HEADER_BITS (DPMR_FS1_BITS + 2 * DPMR_HI_BITS + 24)
#define DPMR_CODES 64       /**< Channel ("colour") codes */

/* Sync words; FS4 (packet data) is FS1 with every symbol negated */
#define DPMR_FS1 0x57FF5F75D577ull
#define DPMR_FS2 0x5FF77Du
#define DPMR_FS3 0x7DDFF5u

/** Header types, HT (490 table 5.11, 658 adds 9 and up) */
#define DPMR_HT_CALL 0       /**< Communication start: a superframe follows */
#define DPMR_HT_CONNECT 1
#define DPMR_HT_DISCONNECT 2
#define DPMR_HT_ACK 3
#define DPMR_HT_SYSTEM 4     /**< Mode 2: channel maintenance (downlink) */

/** Communication modes, M (490 table 5.7) */
#define DPMR_M_VOICE 0
#define DPMR_M_VOICE_SLOW 1  /**< Voice and slow data */
#define DPMR_M_DATA1 2
#define DPMR_M_DATA2 3
#define DPMR_M_PACKET 4
#define DPMR_M_VOICE_DATA 5  /**< Voice, data appended after it */

/** Version, V (490 table 5.15) */
#define DPMR_V_STANDARD 0
#define DPMR_V_MAKER 3       /**< "Manufacturer specific" */

/** Longest text of an ID and its end */
#define DPMR_ID_TEXT 8

/** The control channel of a payload frame, 41 bits */
struct dpmrCch {
    uint8_t fn;      /**< Frame in the superframe, 0 to 3 */
    uint16_t id;     /**< 12 bits: half of the called (0, 1) or own ID */
    uint8_t mode;    /**< DPMR_M_x */
    uint8_t version; /**< DPMR_V_x */
    uint8_t format;  /**< 0 call all, 1 peer to peer; Mode 3 2 and 3 */
    bool emergency;  /**< TS 102 658 only */
    uint32_t slow;   /**< Slow data, 18 bits */
};

/** The information of a header, 72 bits */
struct dpmrHeader {
    uint8_t type;    /**< DPMR_HT_x */
    uint32_t called; /**< 24 bits */
    uint32_t own;    /**< 24 bits: who calls */
    uint8_t mode;
    uint8_t version;
    uint8_t format;
    uint8_t reserved; /**< 2 bits; 658: emergency, power mode */
    uint8_t ciType;   /**< Call information, 3 bits */
    uint8_t ci;       /**< 8 bits */
};

/** The information of an end frame, 17 bits */
struct dpmrEnd {
    uint8_t type;   /**< 0 normal, 1 with a status message */
    uint8_t arq;
    uint8_t wait;
    uint8_t status;
    uint8_t reserved;
};

/** Whiten, or undo it: the sequence starts over at each call */
void dpmr_whiten(uint8_t *bits, unsigned n);

/** CRC-7 of n bits, x^7 + x^3 + 1 */
uint8_t dpmr_crc7(const uint8_t *bits, unsigned n);

/** CRC-8 of n bits, x^8 + x^2 + x + 1 */
uint8_t dpmr_crc8(const uint8_t *bits, unsigned n);

/** The Hamming(12,8) word of a byte, first bit sent in bit 11 */
uint16_t dpmr_hammingEncode(uint8_t data);

/**
 * Read a CCH.
 *
 * @param bits: 72 bits as received.
 * @param soft: each bit's reliability, NULL for all sure.
 * @param c: what it says; written if the CRC passes.
 * @return whether its CRC passed.
 */
bool dpmr_cchDecode(const uint8_t *bits, const uint8_t *soft,
                    struct dpmrCch *c);
void dpmr_cchEncode(const struct dpmrCch *c, uint8_t bits[DPMR_CCH_BITS]);

/** Read one copy of a header's information, as dpmr_cchDecode() */
bool dpmr_headerDecode(const uint8_t *bits, const uint8_t *soft,
                       struct dpmrHeader *h);
void dpmr_headerEncode(const struct dpmrHeader *h, uint8_t bits[DPMR_HI_BITS]);

/**
 * Read an end frame's 72 bits, the same information twice. The second copy
 * is taken either way it is sent: whitened from the start again (490 9.6)
 * or on from the first (658 7.7).
 */
bool dpmr_endDecode(const uint8_t *bits, const uint8_t *soft,
                    struct dpmrEnd *e);
/** Encode it, each copy whitened from the start (490 9.6, 658 11.6) */
void dpmr_endEncode(const struct dpmrEnd *e, uint8_t bits[DPMR_END_BITS]);

/**
 * The channel code of 24 received bits.
 *
 * @return 0 to 63, or -1 if it is no code to within one symbol.
 */
int dpmr_channelCode(const uint8_t *bits);

/** A channel code's 24 bits (0 to 63) */
void dpmr_putChannelCode(uint8_t code, uint8_t bits[24]);

/** The nbits lowest bits of a value, the highest first */
void dpmr_putBits(uint64_t value, unsigned nbits, uint8_t *bits);

/**
 * An ID as the user dials and reads it (490 A.2.1.1.6, 658 A.1.2.1.1.6):
 * seven characters, digits, and * in the last four for a talkgroup's wild
 * cards; "n******" and "*******" for the All Call IDs; else, not a dialled
 * number, # and its six hex digits.
 */
void dpmr_idText(uint32_t id, char text[DPMR_ID_TEXT]);

/** Whether an ID is a talkgroup's by its wild cards, or an All Call */
bool dpmr_idIsGroup(uint32_t id);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_DPMR_CODING_H */
