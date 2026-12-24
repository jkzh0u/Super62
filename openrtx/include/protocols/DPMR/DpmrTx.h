/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_DPMR_TX_H
#define OPENRTX_DPMR_TX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "protocols/DPMR/DpmrCoding.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * dPMR frames to transmit: a conventional call of clear AMBE+2 speech, as
 * ETSI TS 102 490 V1.9.1 (dPMR446) and TS 102 658 V2.6.1 (Modes 1 and 2) lay
 * it out: one header, whole superframes of four frames, an end frame (490
 * 4.2.3, 658 4.2.3.1). The symbols, their rate, deviation and pulse are
 * NXDN48's (490 12.2): NxdnTx.h's modulator sends them.
 *
 * The preamble is as long as wanted while its pattern is not broken (490
 * 6.1.6): DPMR_TX_LEAD periods of nxdnTx_idle(), the same symbols, run into
 * the header's own 72 bits. With the header that is 200 ms, as NXDN's, the
 * time the vocoder needs to get ahead (OpMode_DPMR.cpp).
 */

#define DPMR_TX_LEAD 3 /**< Periods of 40 ms before the header */
#define DPMR_TX_PREAMBLE_BITS 72 /**< In the header frame (490 5.2) */
#define DPMR_TX_END_BITS 96      /**< FS3 and END: 20 ms (490 5.3) */

/** Formats sent, F (490 table 5.8, 658 table 5.52) */
#define DPMR_F_PEER 1   /**< Radio to radio */
#define DPMR_F_UPLINK 2 /**< Mode 2: to a repeater */

/** What the settings' zeroes stand for: called 000000*, own 0000001 */
#define DPMR_TX_CALLED_DEFAULT 10u
#define DPMR_TX_OWN_DEFAULT 1u

/** Common ID addressing's call to all (490 8.1.1), ISF radios */
#define DPMR_ID_ISF_ALL 0xFFFFFFu

/** A call: who calls whom, on which channel code */
struct dpmrTxCall {
    uint32_t called; /**< 24 bits, a radio, a talkgroup or an All Call */
    uint32_t own;    /**< 24 bits, this radio */
    uint8_t code;    /**< Channel code, 0 to 63 */
    uint8_t format;  /**< DPMR_F_x */
};

/** The ID called, from its setting (0: DPMR_TX_CALLED_DEFAULT) */
static inline uint32_t dpmrTx_called(uint32_t setting)
{
    return (setting != 0) ? (setting & 0xFFFFFFu) : DPMR_TX_CALLED_DEFAULT;
}

/** This radio's ID, from its setting (0: DPMR_TX_OWN_DEFAULT) */
static inline uint32_t dpmrTx_own(uint32_t setting)
{
    return (setting != 0) ? (setting & 0xFFFFFFu) : DPMR_TX_OWN_DEFAULT;
}

/**
 * Whether a called ID is of common ID addressing (490 8.1.1): 16 ones at its
 * end. Some of those are a dialled number too (#02FFFF is 0134794) and are
 * taken as that.
 */
bool dpmrTx_isIsf(uint32_t id);

/**
 * The channel code the standards give a frequency. dPMR446 (446.0 to 446.2
 * MHz, 490 tables 6.1 and 6.2): group A (1 to 16) when a common ID is
 * called (dpmrTx_isIsf()), else group B (48 to 63). Elsewhere TS 102 658
 * 6.1.5.1, for a radio without a code: by the 6.25 kHz step in 400 kHz.
 */
uint8_t dpmrTx_autoCode(uint32_t txHz, uint32_t called);

/** The code sent, from its setting (code + 1, 0: dpmrTx_autoCode()) */
uint8_t dpmrTx_code(uint8_t setting, uint32_t txHz, uint32_t called);

/**
 * Read an ID as dpmr_idText() writes it: up to seven digits, the last up to
 * four of them * for a talkgroup (zeros are put in front of fewer), an All
 * Call "n******" or "*******", or # and six hex digits.
 *
 * @param called: false for this radio's own ID, one radio: no *.
 * @return the ID, 0 if it is none (0000000 and n000000 cannot be dialled,
 * 490 A.3.3.4).
 */
uint32_t dpmrTx_parseId(const char *text, bool called);

/** The ID of a dialled number, 1 to 9999999; 0 if it cannot be dialled */
uint32_t dpmrTx_fromNumber(uint32_t number);

/** The dialled number of an ID, its * as 0; 0 if it is none */
uint32_t dpmrTx_toNumber(uint32_t id);

/**
 * The next kind of called ID (the * key): the radio, then with one to four
 * * at the end, the All Call, common ID addressing's, then a radio again.
 */
uint32_t dpmrTx_nextKind(uint32_t id);

/**
 * The next or previous ID of the same kind (up and down): the digits before
 * the *, those that cannot be dialled left out, round at the ends.
 */
uint32_t dpmrTx_stepId(uint32_t id, int step);

/**
 * The header frame: 72 bits of preamble, FS1, the header information, the
 * channel code and the information again.
 *
 * @param bits: 384 bits, one bit per byte.
 */
void dpmrTx_headerFrame(uint8_t bits[DPMR_FRAME_BITS],
                        const struct dpmrTxCall *c);

/**
 * A payload frame.
 *
 * @param part: 0 to 3, the frame in its superframe.
 * @param tch: four AMBE+2 frames of 72 bits, one bit per byte.
 */
void dpmrTx_voiceFrame(uint8_t bits[DPMR_FRAME_BITS],
                       const struct dpmrTxCall *c, unsigned part,
                       const uint8_t *tch);

/** The end frame: DPMR_TX_END_BITS bits */
void dpmrTx_endFrame(uint8_t bits[DPMR_TX_END_BITS]);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_DPMR_TX_H */
