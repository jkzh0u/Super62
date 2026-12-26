/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stddef.h>
#include <string.h>
#include "protocols/DMR/DmrFec.h"
#include "protocols/DMR/DmrLink.h"
#include "protocols/DMR/DmrTrunk.h"

/* CRC masks (ETSI TS 102 361-1, B.3.12); an MBC continuation has none */
#define MASK_CSBK 0xa5a5
#define MASK_MBC_HEADER 0xaaaa

/* Opcodes (ETSI TS 102 361-4, annex B) */
#define CSBKO_C_ALOHA 0x19
#define CSBKO_C_BCAST 0x28
#define CSBKO_P_CLEAR 0x2e
#define CSBKO_PV_GRANT 0x30
#define CSBKO_TV_GRANT 0x31
#define CSBKO_BTV_GRANT 0x32

#define BCAST_CHAN_FREQ 5 /* Announcement type of C_BCAST */

#define LCN_ABSOLUTE 0xfff

/* All individual radios and talkgroups; all radios (annex A) */
#define ALLMSI 0xfffed4u
#define ALLMSID 0xffffffu

/* An absolute frequency (table C.7): MHz, and steps of 125 Hz */
#define ABS_MHZ_MIN 50
#define ABS_MHZ_MAX 999
#define ABS_STEP_MAX 7999
#define ABS_STEP_HZ 125

/** n bits from bit "at" of a block, the first the most significant */
static uint32_t bitsAt(const uint8_t *b, unsigned at, unsigned n)
{
    uint32_t v = 0;

    for (unsigned i = at; i < at + n; i++)
        v = (v << 1) | ((b[i / 8] >> (7 - i % 8)) & 1);
    return v;
}

static bool crcOk(const uint8_t info[12], uint16_t mask)
{
    uint16_t crc = dmrFec_crcCcitt(info, 10) ^ mask;

    return crc == (uint16_t)(((uint16_t)info[10] << 8) | info[11]);
}

/** The fields of a CSBK or an MBC header */
static bool fields(const uint8_t info[12], struct dmrTrunkMsg *out)
{
    uint8_t op = info[0] & 0x3f;

    memset(out, 0, sizeof(*out));
    out->cc = -1;
    /* Protected, or a manufacturer's */
    if ((info[0] & 0x40) != 0 || info[1] != 0)
        return false;

    switch (op) {
        case CSBKO_C_ALOHA:
            out->type = DMR_TRUNK_MSG_ALOHA;
            return true;

        case CSBKO_C_BCAST:
            out->type = DMR_TRUNK_MSG_BCAST;
            if (bitsAt(info, 16, 5) == BCAST_CHAN_FREQ) {
                out->type = DMR_TRUNK_MSG_CHAN_FREQ;
                out->lcn = (uint16_t)bitsAt(info, 68, 12);
            }
            return true;

        case CSBKO_PV_GRANT:
        case CSBKO_TV_GRANT:
        case CSBKO_BTV_GRANT:
            out->type = DMR_TRUNK_MSG_GRANT;
            out->lcn = (uint16_t)bitsAt(info, 16, 12);
            out->slot = (uint8_t)(1 + bitsAt(info, 28, 1));
            out->emergency = bitsAt(info, 30, 1) != 0;
            out->group = (op != CSBKO_PV_GRANT);
            out->dst = bitsAt(info, 32, 24);
            out->src = bitsAt(info, 56, 24);
            return true;

        case CSBKO_P_CLEAR:
            out->type = DMR_TRUNK_MSG_CLEAR;
            out->group = bitsAt(info, 31, 1) != 0;
            out->dst = bitsAt(info, 32, 24);
            out->src = bitsAt(info, 56, 24);
            return true;

        default:
            return false;
    }
}

bool dmrTrunk_parseCsbk(const uint8_t info[12], struct dmrTrunkMsg *out)
{
    memset(out, 0, sizeof(*out));
    if (!crcOk(info, MASK_CSBK) || !fields(info, out))
        return false;
    /* A single block names a logical channel: absolute parameters and
     * Chan_Freq need an MBC */
    if (out->type == DMR_TRUNK_MSG_GRANT
        && (out->lcn == 0 || out->lcn == LCN_ABSOLUTE))
        return false;
    if (out->type == DMR_TRUNK_MSG_CHAN_FREQ) {
        out->type = DMR_TRUNK_MSG_BCAST;
        out->lcn = 0;
    }
    return true;
}

bool dmrTrunk_parseMbc(const uint8_t header[12], const uint8_t cont[12],
                       struct dmrTrunkMsg *out)
{
    memset(out, 0, sizeof(*out));
    if (!crcOk(header, MASK_MBC_HEADER) || !crcOk(cont, 0)
        || !fields(header, out))
        return false;
    if (out->type == DMR_TRUNK_MSG_GRANT) {
        if (out->lcn != LCN_ABSOLUTE)
            return false;
    } else if (out->type != DMR_TRUNK_MSG_CHAN_FREQ) {
        return false;
    }

    /* The last block, unprotected, of the header's opcode, channel
     * parameters of type 0 */
    if ((cont[0] & 0xc0) != 0x80 || (cont[0] & 0x3f) != (header[0] & 0x3f)
        || bitsAt(cont, 16, 4) != 0)
        return false;

    uint16_t lcn = (uint16_t)bitsAt(cont, 22, 12);
    uint32_t mhz = bitsAt(cont, 57, 10);
    uint32_t step = bitsAt(cont, 67, 13);
    if (mhz < ABS_MHZ_MIN || mhz > ABS_MHZ_MAX || step > ABS_STEP_MAX)
        return false;
    out->hz = mhz * 1000000u + step * ABS_STEP_HZ;

    if (out->type == DMR_TRUNK_MSG_GRANT) {
        out->cc = (int8_t)bitsAt(cont, 12, 4);
        out->lcn = (lcn == LCN_ABSOLUTE) ? 0 : lcn;
    } else {
        if (out->lcn == LCN_ABSOLUTE)
            out->lcn = lcn;
        if (out->lcn != lcn || lcn == 0 || lcn == LCN_ABSOLUTE)
            return false;
    }
    return true;
}

void dmrTrunk_clear(struct dmrTrunk *t)
{
    memset(t, 0, sizeof(*t));
}

void dmrTrunk_init(struct dmrTrunk *t, uint32_t hz)
{
    if (hz != t->ccHz && hz != 0)
        t->nLearnt = 0;
    uint32_t cc = (hz != 0) ? hz : t->ccHz;

    memset(t, 0, offsetof(struct dmrTrunk, nListed));
    t->ccHz = cc;
    t->nListed = 0;
    t->site = 0;
    t->inCcs = false;
}

void dmrTrunk_addChannel(struct dmrTrunk *t, uint32_t hz, uint16_t lcn,
                         bool control)
{
    if (control && !t->inCcs && t->site < 255)
        t->site++;
    t->inCcs = control;
    if (control && hz == t->ccHz)
        t->ccListed = true;
    if (t->nListed >= DMR_TRUNK_LISTED || hz == 0)
        return;
    struct dmrTrunkChannel *c = &t->listed[t->nListed++];
    c->hz = hz;
    c->lcn = lcn;
    c->site = t->site;
    c->control = control;
}

uint32_t dmrTrunk_lcnHz(const struct dmrTrunk *t, uint16_t lcn)
{
    if (lcn == 0)
        return 0;

    uint8_t site = 0;
    for (uint8_t i = 0; i < t->nListed; i++)
        if (t->listed[i].control && t->listed[i].hz == t->ccHz) {
            site = t->listed[i].site;
            break;
        }
    /* The control channel's site; unlisted, the sites must agree */
    uint32_t hz = 0;
    bool differ = false;
    for (uint8_t i = 0; i < t->nListed; i++) {
        const struct dmrTrunkChannel *c = &t->listed[i];
        if (c->lcn != lcn || (site != 0 && c->site != site))
            continue;
        if (hz != 0 && hz != c->hz)
            differ = true;
        hz = c->hz;
    }
    if (hz != 0 && !differ)
        return hz;

    for (uint8_t i = 0; i < t->nLearnt; i++)
        if (t->learnt[i].lcn == lcn)
            return t->learnt[i].hz;
    return 0;
}

static void learn(struct dmrTrunk *t, uint16_t lcn, uint32_t hz)
{
    if (lcn == 0 || lcn >= LCN_ABSOLUTE || hz == 0)
        return;
    for (uint8_t i = 0; i < t->nLearnt; i++)
        if (t->learnt[i].lcn == lcn) {
            t->learnt[i].hz = hz;
            return;
        }
    if (t->nLearnt == DMR_TRUNK_LEARNT) {
        memmove(&t->learnt[0], &t->learnt[1],
                (DMR_TRUNK_LEARNT - 1) * sizeof(t->learnt[0]));
        t->nLearnt--;
    }
    t->learnt[t->nLearnt].lcn = lcn;
    t->learnt[t->nLearnt].hz = hz;
    t->nLearnt++;
}

static void keepCc(struct dmrTrunk *t, uint32_t hz)
{
    if (hz == 0)
        return;
    for (uint8_t i = 0; i < t->nCc; i++)
        if (t->ccKept[i] == hz)
            return;
    if (t->nCc == DMR_TRUNK_CC_KEPT) {
        memmove(&t->ccKept[0], &t->ccKept[1],
                (DMR_TRUNK_CC_KEPT - 1) * sizeof(t->ccKept[0]));
        t->nCc--;
    }
    t->ccKept[t->nCc++] = hz;
}

bool dmrTrunk_burst(struct dmrTrunk *t, uint8_t slot, uint8_t dataType,
                    const uint8_t *info, long long now,
                    struct dmrTrunkMsg *out)
{
    if (slot < 1 || slot > 2)
        return false;
    uint8_t i = slot - 1;
    bool waiting = t->mbcOn[i] && now - t->mbcAt[i] <= DMR_TRUNK_MBC_MS;
    /* An MBC is consecutive bursts of its timeslot: any other ends it */
    t->mbcOn[i] = false;
    if (info == NULL)
        return false;

    switch (dataType) {
        case DMR_DT_CSBK:
            return dmrTrunk_parseCsbk(info, out);
        case DMR_DT_MBC_HEADER:
            memcpy(t->mbc[i], info, sizeof(t->mbc[i]));
            t->mbcOn[i] = true;
            t->mbcAt[i] = now;
            return false;
        case DMR_DT_MBC_CONTINUATION:
            return waiting && dmrTrunk_parseMbc(t->mbc[i], info, out);
        default:
            return false;
    }
}

static enum dmrTrunkAction goBack(struct dmrTrunk *t, long long now,
                                  const char *why)
{
    t->away = false;
    t->why = why;
    /* Still a control channel: its grants are followed at once */
    t->ccAt = now;
    return DMR_TRUNK_RETURN;
}

static void skip(struct dmrTrunk *t, long long now)
{
    t->skipOn = true;
    t->skipDst = t->dst;
    t->skipLast = now;
}

static bool ccFresh(const struct dmrTrunk *t, long long now)
{
    return t->ccListed
        || (t->ccSeen && now - t->ccAt < DMR_TRUNK_CC_FRESH_MS);
}

static enum dmrTrunkAction grant(struct dmrTrunk *t,
                                 const struct dmrTrunkMsg *m, uint32_t hold,
                                 long long now)
{
    if (t->away || !ccFresh(t, now))
        return DMR_TRUNK_STAY;
    learn(t, m->lcn, m->hz);

    if (t->skipOn) {
        if (now - t->skipLast >= DMR_TRUNK_SKIP_MS) {
            t->skipOn = false;
        } else if (m->dst == t->skipDst) {
            t->skipLast = now; /* Still on */
            return DMR_TRUNK_STAY;
        }
    }
    if (t->emptyOn && m->dst == t->emptyDst && now < t->emptyUntil)
        return DMR_TRUNK_STAY;
    if (hold != 0 && (!m->group || m->dst != hold))
        return DMR_TRUNK_STAY;

    uint32_t hz = (m->hz != 0) ? m->hz : dmrTrunk_lcnHz(t, m->lcn);
    if (hz == 0) {
        t->unknownLcn = m->lcn;
        return DMR_TRUNK_STAY;
    }

    keepCc(t, t->ccHz);
    t->away = true;
    t->voice = false;
    t->group = m->group;
    t->slot = m->slot;
    t->cc = m->cc;
    t->lcn = m->lcn;
    t->trafficHz = hz;
    t->dst = m->dst;
    t->src = m->src;
    t->tunedAt = now;
    t->lastVoice = now;
    return DMR_TRUNK_FOLLOW;
}

enum dmrTrunkAction dmrTrunk_message(struct dmrTrunk *t,
                                     const struct dmrTrunkMsg *m,
                                     uint8_t slot, uint32_t hold,
                                     long long now)
{
    switch (m->type) {
        case DMR_TRUNK_MSG_CHAN_FREQ:
            learn(t, m->lcn, m->hz);
            /* fall through */
        case DMR_TRUNK_MSG_ALOHA:
        case DMR_TRUNK_MSG_BCAST:
            if (!t->away) {
                t->ccSeen = true;
                t->ccAt = now;
                keepCc(t, t->ccHz);
            }
            return DMR_TRUNK_STAY;

        case DMR_TRUNK_MSG_GRANT:
            return grant(t, m, hold, now);

        case DMR_TRUNK_MSG_CLEAR: {
            if (!t->away || slot != t->slot)
                return DMR_TRUNK_STAY;
            bool ours;
            if (m->group)
                ours = t->group && m->dst == t->dst;
            else
                ours = m->dst == ALLMSI || m->dst == ALLMSID
                    || (!t->group && (m->dst == t->dst || m->dst == t->src));
            return ours ? goBack(t, now, "cleared") : DMR_TRUNK_STAY;
        }

        default:
            return DMR_TRUNK_STAY;
    }
}

enum dmrTrunkAction dmrTrunk_voice(struct dmrTrunk *t, uint8_t slot,
                                   bool playable, long long now)
{
    if (!t->away || slot != t->slot)
        return DMR_TRUNK_STAY;
    if (!playable) {
        skip(t, now);
        return goBack(t, now, "encrypted");
    }
    t->voice = true;
    t->lastVoice = now;
    return DMR_TRUNK_STAY;
}

enum dmrTrunkAction dmrTrunk_call(struct dmrTrunk *t, uint8_t slot, bool group,
                                  uint32_t dst, long long now)
{
    if (!t->away || slot != t->slot)
        return DMR_TRUNK_STAY;
    /* A private call's ends swap as the parties take turns */
    bool ours = (group == t->group)
             && (dst == t->dst || (!group && dst == t->src));
    return ours ? DMR_TRUNK_STAY :
                  goBack(t, now, "the channel went to another call");
}

enum dmrTrunkAction dmrTrunk_tick(struct dmrTrunk *t, uint32_t hold,
                                  long long now)
{
    if (!t->away)
        return DMR_TRUNK_STAY;
    if (hold != 0 && (!t->group || t->dst != hold))
        return goBack(t, now, "another talkgroup held");
    if (!t->voice) {
        if (now - t->tunedAt <= DMR_TRUNK_ACQUIRE_MS)
            return DMR_TRUNK_STAY;
        t->emptyOn = true;
        t->emptyDst = t->dst;
        t->emptyUntil = now + DMR_TRUNK_EMPTY_MS;
        return goBack(t, now, "no voice there");
    }
    if (now - t->lastVoice > DMR_TRUNK_HANG_MS)
        return goBack(t, now, "call over");
    return DMR_TRUNK_STAY;
}

enum dmrTrunkAction dmrTrunk_leave(struct dmrTrunk *t, long long now)
{
    if (!t->away)
        return DMR_TRUNK_STAY;
    skip(t, now);
    return goBack(t, now, "call left");
}

uint32_t dmrTrunk_target(const struct dmrTrunk *t)
{
    return t->away ? t->trafficHz : t->ccHz;
}

bool dmrTrunk_txRefused(const struct dmrTrunk *t, uint32_t hz)
{
    if (t->away || (t->ccSeen && hz == t->ccHz))
        return true;
    for (uint8_t i = 0; i < t->nCc; i++)
        if (t->ccKept[i] == hz)
            return true;
    for (uint8_t i = 0; i < t->nListed; i++)
        if (t->listed[i].hz == hz)
            return true;
    for (uint8_t i = 0; i < t->nLearnt; i++)
        if (t->learnt[i].hz == hz)
            return true;
    return false;
}
