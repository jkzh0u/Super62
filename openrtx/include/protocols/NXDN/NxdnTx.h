/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_NXDN_TX_H
#define OPENRTX_NXDN_TX_H

#include <stdbool.h>
#include <stdint.h>
#include "protocols/NXDN/NxdnCoding.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * NXDN frames to transmit, as a conventional radio sends a voice call
 * (RDCH, direction inbound): a header frame twice (VCALL in both FACCH1),
 * voice frames in superframes of four (the VCALL spread over their SACCH,
 * four AMBE+2 frames each), then a TX_REL frame. The header and TX_REL
 * frames carry an IDLE message in their SACCH (NXDN TS 1-B 4.1.3). Then the
 * 4FSK modulator, to 48 kHz: root raised cosine (roll-off 0.2) times the
 * sinc of a held symbol (TS 1-A 3.4).
 *
 * NXDN48: 2400 symbols/s, a frame is 80 ms. Checked bit for bit against
 * MMDVMHost's NXDN coding (tests/unit/nxdn_tx.cpp).
 *
 * NXDN96 (nxdnTxCall.rate96): 4800 symbols/s, a frame is 40 ms, the half
 * rate vocoder (EHR). The same frames, but a voice frame's four AMBE+2
 * frames are 80 ms of speech, so only a superframe's first and third frames
 * carry voice; the second and fourth carry the VCALL in two FACCH1 (TS 1-B
 * 4.1.2.1, figure 4.1-5). Checked bit for bit against the standard's own
 * test frames (TS 2-B table 6.7-12).
 */

#define NXDN_TX_HEADERS 2 /**< More in a row are not allowed (TS 1-B 4.1.1) */
#define NXDN_TX_VOICE_FRAMES 4 /**< AMBE+2 frames in a voice frame */

/** The RAN sent, from its setting (RAN + 1, 0: RAN 1) */
static inline uint8_t nxdnTx_ran(uint8_t setting)
{
    return (setting != 0) ? (uint8_t)((setting - 1) & 0x3f) : 1;
}

/** The talkgroup called, from its setting (0: 1) */
static inline uint16_t nxdnTx_talkgroup(uint16_t setting)
{
    return (setting != 0) ? setting : 1;
}

/** This radio's unit ID, from its setting (0: 1) */
static inline uint16_t nxdnTx_unitId(uint16_t setting)
{
    return (setting != 0) ? setting : 1;
}

/** A call: who calls whom, on which RAN */
struct nxdnTxCall {
    bool group;   /**< Group call, else to a unit */
    uint16_t src; /**< This radio */
    uint16_t dst; /**< Talkgroup or unit called */
    uint8_t ran;  /**< 0 to 63 */
    bool rate96;  /**< NXDN96, else NXDN48 */
};

/**
 * @param part: 0 to 3, the frame in its superframe.
 * @return true if it carries voice (nxdnTx_voiceFrame()), false if it is
 * NXDN96's nxdnTx_facchFrame().
 */
static inline bool nxdnTx_hasVoice(const struct nxdnTxCall *c, unsigned part)
{
    return !c->rate96 || (part & 1) == 0;
}

/**
 * The header frame: the VCALL in both FACCH1.
 *
 * @param bits: 384 bits, one bit per byte, scrambled, ready to send.
 */
void nxdnTx_headerFrame(uint8_t bits[384], const struct nxdnTxCall *c);

/**
 * Voice frame part of a superframe.
 *
 * @param part: 0 to 3, the quarter of the VCALL its SACCH carries.
 * @param vch: four AMBE+2 frames of 72 bits, one bit per byte.
 */
void nxdnTx_voiceFrame(uint8_t bits[384], const struct nxdnTxCall *c,
                       unsigned part, const uint8_t *vch);

/**
 * NXDN96's superframe part without voice (1 and 3): the VCALL in both
 * FACCH1, and its quarter in the SACCH.
 */
void nxdnTx_facchFrame(uint8_t bits[384], const struct nxdnTxCall *c,
                       unsigned part);

/**
 * The end of the call: TX_REL in both FACCH1.
 */
void nxdnTx_endFrame(uint8_t bits[384], const struct nxdnTxCall *c);

/**
 * Four AMBE+2 silence frames, 288 bits, for a voice frame.
 */
void nxdnTx_silence(uint8_t *vch);

/** 40 ms of NXDN48, a modulator period; NXDN96's takes two */
#define NXDN_TX_PAD_BITS 192
/*
 * Modulator periods (40 ms) before the header, all idle symbols but for the
 * preamble's end: as many as put the first voice frame 200 ms after key-up
 * at both rates, the time the vocoder needs to get ahead (OpMode_NXDN.cpp).
 * The length is free (TS 1-A 4.4.3).
 */
#define NXDN_TX_LEAD_48 1
#define NXDN_TX_LEAD_96 3

/**
 * The preamble sent before the first frame, as MMDVM sends it: idle
 * symbols (+3 +3 -3 -3 repeated), then the 24 bits 0x5775FD just before
 * the FSW.
 *
 * @param bits: NXDN_TX_PAD_BITS bits, one bit per byte.
 */
void nxdnTx_preamble(uint8_t bits[NXDN_TX_PAD_BITS]);

/**
 * Idle symbols (+3 +3 -3 -3 repeated), after the last frame: they push its
 * last symbols out of the modulator's filter.
 *
 * @param bits: NXDN_TX_PAD_BITS bits, one bit per byte.
 */
void nxdnTx_idle(uint8_t bits[NXDN_TX_PAD_BITS]);

#define NXDN_MOD_RATE 48000
#define NXDN_MOD_SPS 20     /**< NXDN48; NXDN96 half */
#define NXDN_MOD_TAPS 161   /**< Eight symbols and one; NXDN96 81 */
#define NXDN_MOD_SYMBOLS 96 /**< Each period, 40 ms; NXDN96 twice as many */
#define NXDN_MOD_SAMPLES (NXDN_MOD_SYMBOLS * NXDN_MOD_SPS) /**< Both rates */
/** Outer deviation, Hz (TS 1-A table 3.3-1); the inner is a third */
#define NXDN_MOD_OUTER_48 1050.0f
#define NXDN_MOD_OUTER_96 2400.0f

struct nxdnMod {
    float h[NXDN_MOD_TAPS];
    float gain;     /**< Sample value of a +3 symbol, sustained */
    int8_t hist[8]; /**< Last symbols of the previous period */
    uint8_t sps;    /**< Samples a symbol */
};

/**
 * @param outer: sample value of a sustained +3 symbol (outer deviation).
 * @param rate96: NXDN96, else NXDN48.
 */
void nxdnMod_init(struct nxdnMod *m, float outer, bool rate96);

/**
 * One 40 ms period: 96 symbols, or 192 of NXDN96.
 *
 * @param bits: one bit per byte: 192 bits, half a frame, or 384 bits of
 * NXDN96, a whole one.
 * @param out: NXDN_MOD_SAMPLES samples.
 */
void nxdnMod_period(struct nxdnMod *m, const uint8_t *bits, int16_t *out);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_NXDN_TX_H */
