/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAST_COPY_CC_H
#define FAST_COPY_CC_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "protocols/DMR/DmrDemod.h"
#include "protocols/DMR/DmrFec.h"
#include "protocols/DMR/DmrLink.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Fast copy of a DMR radio (core/fast_copy.h): its colour code, read from
 * the bursts themselves, voted over several of them.
 *
 * The receiver's status keeps the colour code of the last burst decoded,
 * whatever its quality: a slot type passes its Golay(20,8) code with three
 * errors corrected (a third of random words do), an EMB its QR(16,7,6) code
 * with two (a quarter of them). One such burst gave fast copy its colour
 * code. Worse, joining a call late (as fast copy does: the other radio is
 * keyed long before the sweep finds it) with the discriminator's polarity
 * not learnt yet, every voice sync reads as a data sync, the voice bits
 * where a slot type would be pass now and then, and the receiver never
 * sees a data burst to correct its polarity: a wrong colour code, and no
 * call decoded (the "no CC or any other info" seen on air).
 *
 * Here the colour code is taken only from fields with at most one bit
 * corrected: the slot type of a data burst (CC in its top four bits) and
 * the EMB of voice bursts B to F (CC in its top four bits, with a link
 * control start/stop that must fit the burst's place in the superframe).
 * Both polarities are tried; a polarity-flipped field never decodes (no
 * codeword of either code is within one bit of another one flipped), so
 * the votes also say which polarity is right. A colour code is confirmed
 * with FCCC_CONFIRM votes and at least FCCC_MARGIN times those of any other.
 */

/** Votes for a colour code before it is confirmed */
#define FCCC_CONFIRM 4
/** ... and this many times the votes of any other code (or polarity) */
#define FCCC_MARGIN 3
/** Bits a field may have corrected and still vote */
#define FCCC_MAX_ERRORS 1

/* Burst layout (ETSI TS 102 361-1, 9.1), as DmrLink.c */
#define FCCC_SLOT_TYPE1 98
#define FCCC_EMB1 108
#define FCCC_EMB2 148
#define FCCC_SLOT_TYPE2 156

struct fcCc {
    /** Votes by polarity (0 as demodulated, 1 flipped) and colour code */
    uint8_t votes[2][16];
    /** A voice burst A seen, by polarity and timeslot (base station
     * downlinks interleave two), and its burst index */
    bool aKnown[2][2];
    uint32_t aIndex[2][2];
};

struct fcCcResult {
    bool heard;      /**< A field has voted */
    bool confirmed;  /**< cc is confirmed */
    uint8_t cc;      /**< The colour code with the most votes, 0 to 15 */
    uint8_t votes;   /**< Its votes */
    uint8_t others;  /**< The most votes of any other */
    bool flipped;    /**< Read with the polarity flipped: the receiver's
                          is wrong */
};

/** Start over (a new frequency) */
static inline void fcCc_reset(struct fcCc *c)
{
    memset(c, 0, sizeof(*c));
}

/** Bits of a field as a number, MSB first, sign bits flipped if asked (the
 * field starts on a dibit) */
static inline uint32_t fcCc_bits(const struct dmrBurst *b, unsigned at,
                                 unsigned n, bool flip, uint32_t v)
{
    for (unsigned i = 0; i < n; i++) {
        uint8_t bit = b->bits[at + i] & 1;
        if (flip && (i % 2) == 0)
            bit ^= 1;
        v = (v << 1) | bit;
    }
    return v;
}

static inline void fcCc_vote(struct fcCc *c, int p, uint8_t cc)
{
    if (c->votes[p][cc & 15] < UINT8_MAX)
        c->votes[p][cc & 15]++;
}

/**
 * The EMB's link control start/stop fits voice burst pos (1 = B ... 5 = F):
 * B starts the embedded link control (1), C and D go on (3), E ends it (2),
 * F carries none or a reverse channel (0); 0 anywhere (no embedded LC).
 */
static inline bool fcCc_lcssFits(unsigned pos, uint8_t lcss)
{
    static const uint8_t expect[6] = { 0, 1, 3, 3, 2, 0 };
    return lcss == 0 || (pos < 6 && lcss == expect[pos]);
}

/**
 * A burst from the demodulator (before the link layer).
 */
static inline void fcCc_burst(struct fcCc *c, const struct dmrBurst *b)
{
    uint32_t step = b->cachValid ? 2u : 1u;
    int ts = b->cachValid ? (int)(b->index & 1u) : 0;

    for (int p = 0; p < 2; p++) {
        if (b->sync != DMR_SYNC_NONE) {
            /* A data sync with this polarity (a voice one read flipped) */
            bool data = (b->voice == (p == 1));
            if (!data) {
                c->aKnown[p][ts] = true;
                c->aIndex[p][ts] = b->index;
                continue;
            }
            c->aKnown[p][ts] = false;
            uint32_t w = fcCc_bits(b, FCCC_SLOT_TYPE1, 10, p == 1, 0);
            w = fcCc_bits(b, FCCC_SLOT_TYPE2, 10, p == 1, w);
            uint8_t st;
            int e = dmrFec_golay2087Decode(w, &st);
            /* Data types 11 to 15 are reserved: not a slot type */
            if (e >= 0 && e <= FCCC_MAX_ERRORS
                && (st & 15) <= DMR_DT_RATE_1_DATA)
                fcCc_vote(c, p, (uint8_t)(st >> 4));
            continue;
        }
        /* No sync: voice burst B to F after an A of this polarity */
        if (!c->aKnown[p][ts])
            continue;
        uint32_t d = b->index - c->aIndex[p][ts];
        if (d % step != 0)
            continue;
        uint32_t pos = d / step;
        if (pos < 1 || pos > 5) {
            c->aKnown[p][ts] = false;
            continue;
        }
        uint32_t w = fcCc_bits(b, FCCC_EMB1, 8, p == 1, 0);
        w = fcCc_bits(b, FCCC_EMB2, 8, p == 1, w);
        uint8_t emb;
        int e = dmrFec_qr1676Decode((uint16_t)w, &emb);
        if (e >= 0 && e <= FCCC_MAX_ERRORS && fcCc_lcssFits(pos, emb & 3))
            fcCc_vote(c, p, (uint8_t)(emb >> 3));
    }
}

/** What the votes say */
static inline void fcCc_result(const struct fcCc *c, struct fcCcResult *r)
{
    int bp = 0, bc = 0;
    for (int p = 0; p < 2; p++)
        for (int k = 0; k < 16; k++)
            if (c->votes[p][k] > c->votes[bp][bc]) {
                bp = p;
                bc = k;
            }
    uint8_t best = c->votes[bp][bc], other = 0;
    for (int p = 0; p < 2; p++)
        for (int k = 0; k < 16; k++)
            if ((p != bp || k != bc) && c->votes[p][k] > other)
                other = c->votes[p][k];
    r->heard = best > 0;
    r->cc = (uint8_t)bc;
    r->votes = best;
    r->others = other;
    r->flipped = (bp == 1);
    r->confirmed = (best >= FCCC_CONFIRM)
                && ((unsigned)best >= FCCC_MARGIN * (unsigned)other);
}

/** The receiver's polarity was flipped: the votes follow it */
static inline void fcCc_flipped(struct fcCc *c)
{
    uint8_t v[16];
    memcpy(v, c->votes[0], sizeof(v));
    memcpy(c->votes[0], c->votes[1], sizeof(v));
    memcpy(c->votes[1], v, sizeof(v));
    memset(c->aKnown, 0, sizeof(c->aKnown));
}

/**
 * The result packed in a word, for the UI to read without a lock:
 * bit 31 heard, 30 confirmed, 29 flipped, 24-27 cc, 8-15 votes, 0-7 others.
 */
static inline uint32_t fcCc_pack(const struct fcCcResult *r)
{
    return (r->heard ? 1u << 31 : 0) | (r->confirmed ? 1u << 30 : 0)
         | (r->flipped ? 1u << 29 : 0) | ((uint32_t)(r->cc & 15) << 24)
         | ((uint32_t)r->votes << 8) | r->others;
}

static inline void fcCc_unpack(uint32_t w, struct fcCcResult *r)
{
    r->heard = (w >> 31) & 1;
    r->confirmed = (w >> 30) & 1;
    r->flipped = (w >> 29) & 1;
    r->cc = (uint8_t)((w >> 24) & 15);
    r->votes = (uint8_t)(w >> 8);
    r->others = (uint8_t)w;
}

#ifdef __cplusplus
}
#endif

#endif /* FAST_COPY_CC_H */
