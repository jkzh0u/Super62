/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "protocols/DPMR/DpmrLink.h"
#include "protocols/DPMR/DpmrVoice.h"

/* FS2 and FS1, all outer symbols: +1 is +3 */
static const float fs2[12] = { 1, 1, -1, -1, -1, -1, 1, -1, 1, -1, -1, 1 };
static const float fs1[24] = { 1, 1, 1,  -1, -1, -1, -1, -1, 1, 1, -1, -1,
                               1, -1, 1, 1,  -1, 1,  1,  1,  1, -1, 1, -1 };
static const struct nxdnSyncWords dpmrWords = {
    .frame = fs2,
    .frameSymbols = 12,
    .every = 2,
    .header = fs1,
    .headerSymbols = 24,
    .headerLength = DPMR_HEADER_BITS / 2,
};

/* From a header's end to that of the first pair of payload frames, in the
 * demodulator's samples (24 kHz), and some to spare */
#define HEADER_RECENT ((2 * NXDN_FRAME_SYMBOLS + 48) * NXDN_DEMOD_SPS)

/* Bits of FS3 that may be wrong for the end of a call on */
#define FS3_ERRORS 3

/*
 * Bit errors in the first code words of the last eight voice frames, in
 * frames whose control channel is right: bits that are no Golay words are
 * 3.4 from one on average (27 in eight frames, +-2), AMBE+2 on a signal
 * that poor (one bit in seven wrong) has no control channel left
 */
#define OTHER_VOCODER_ABOVE 21
#define OTHER_VOCODER_BELOW 14

static void emit(struct dpmrLink *l, const struct dpmrEvent *ev)
{
    if (l->onEvent != NULL)
        l->onEvent(l->user, ev);
}

static void emitCall(struct dpmrLink *l, enum dpmrCallWhat what, bool endHeard)
{
    struct dpmrEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = DPMR_EV_CALL;
    ev.u.call.what = what;
    ev.u.call.endHeard = endHeard;
    ev.u.call.call = l->call;
    emit(l, &ev);
}

static void setLocked(struct dpmrLink *l, bool locked)
{
    if (l->locked == locked)
        return;
    l->locked = locked;
    struct dpmrEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = DPMR_EV_LOCK;
    ev.u.lock.locked = locked;
    emit(l, &ev);
}

static void endCall(struct dpmrLink *l, bool endHeard)
{
    if (l->active) {
        l->active = false;
        emitCall(l, DPMR_CALL_END, endHeard);
    }
    memset(&l->call, 0, sizeof(l->call));
    l->c0Count = 0;
}

/** The signal is over, or was none: end the call, look for the next */
static void release(struct dpmrLink *l, bool endHeard)
{
    endCall(l, endHeard);
    l->headerKnown = false;
    l->lastPairOk = false;
    l->held = false;
    l->lost = 0;
    nxdnDemod_reset(&l->demod);
    setLocked(l, false);
}

static bool isEnd(const uint8_t *bits)
{
    unsigned wrong = 0;
    for (unsigned i = 0; i < DPMR_SYNC_BITS; i++)
        wrong += bits[i] ^ ((DPMR_FS3 >> (DPMR_SYNC_BITS - 1 - i)) & 1);
    return wrong <= FS3_ERRORS;
}

static void headerFrame(struct dpmrLink *l, const struct nxdnFrame *f)
{
    const unsigned hi0 = DPMR_FS1_BITS, cc = hi0 + DPMR_HI_BITS,
                   hi1 = cc + 24;
    struct dpmrEvent ev;

    /* The other way round it is a packet data header (FS4) */
    if (l->demod.polarityKnown && f->inverted != l->demod.inverted)
        return;
    memset(&ev, 0, sizeof(ev));
    ev.type = DPMR_EV_HEADER;
    struct dpmrHeader *h = &ev.u.header.header;
    if (!dpmr_headerDecode(&f->bits[hi0], &f->soft[hi0], h)
        && !dpmr_headerDecode(&f->bits[hi1], &f->soft[hi1], h))
        return;
    ev.u.header.code = dpmr_channelCode(&f->bits[cc]);
    if (h->type == DPMR_HT_CALL) {
        l->headerKnown = true;
        l->header = *h;
        l->headerCode = ev.u.header.code;
        l->headerAt = l->demod.n;
    }
    emit(l, &ev);
}

/** Whether the speech is AMBE+2 at all: nothing in the frames says */
static void checkVocoder(struct dpmrLink *l, const uint8_t *bits)
{
    const unsigned size = sizeof(l->c0);
    for (unsigned i = 0; i < DPMR_TCH_FRAMES; i++) {
        uint16_t data;
        l->c0[l->c0At] = (uint8_t)dpmrVoice_firstWord(&bits[i * DPMR_TCH_BITS],
                                                      &data);
        l->c0At = (uint8_t)((l->c0At + 1) % size);
        if (l->c0Count < size)
            l->c0Count++;
    }
    if (l->c0Count < size)
        return;
    unsigned sum = 0;
    for (unsigned i = 0; i < size; i++)
        sum += l->c0[i];
    if (sum > OTHER_VOCODER_ABOVE)
        l->call.otherVocoder = true;
    else if (sum < OTHER_VOCODER_BELOW)
        l->call.otherVocoder = false;
}

/** Whether a payload frame has speech: modes 0 and 1, and 5 until its data
 * starts (the DP bits of its slow data field, 490 5.9.2) */
static bool hasSpeech(const struct dpmrCch *c)
{
    if (c->mode == DPMR_M_VOICE || c->mode == DPMR_M_VOICE_SLOW)
        return true;
    return c->mode == DPMR_M_VOICE_DATA && ((c->slow >> 11) & 3) == 0;
}

static void emitVoice(struct dpmrLink *l, const uint8_t *bits,
                      const uint8_t *soft, uint8_t fn)
{
    if (l->call.otherVocoder)
        return;
    struct dpmrEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = DPMR_EV_VOICE;
    ev.u.voice.bits = bits;
    ev.u.voice.soft = soft;
    ev.u.voice.scrambled = l->call.scrambled;
    ev.u.voice.pos = (uint8_t)(DPMR_TCH_FRAMES * fn);
    emit(l, &ev);
}

/** A whole ID, both halves' CRCs right */
static void setId(struct dpmrLink *l, bool own, uint32_t id)
{
    struct dpmrCall *c = &l->call;
    bool known = own ? c->ownKnown : c->calledKnown;
    uint32_t was = own ? c->own : c->called;

    if (l->active && known && was != id) {
        /* Another call straight after, the end not heard */
        struct dpmrCall next = *c;
        next.calledKnown = false;
        next.ownKnown = false;
        next.late = true;
        endCall(l, false);
        l->call = next;
        l->active = true;
        if (own) {
            /* Whom it is to was read just before */
            l->call.called = next.called;
            l->call.calledKnown = true;
        }
        c = &l->call;
        emitCall(l, DPMR_CALL_START, false);
    }
    if (own) {
        c->own = id;
        c->ownKnown = true;
    } else {
        c->called = id;
        c->calledKnown = true;
    }
}

/** Open a call on the pair of frames just in */
static void openCall(struct dpmrLink *l, bool named)
{
    struct dpmrCall *c = &l->call;

    if (named) {
        c->called = l->header.called;
        c->own = l->header.own;
        c->calledKnown = c->ownKnown = true;
        if (!c->codeKnown && l->headerCode >= 0) {
            c->code = (uint8_t)l->headerCode;
            c->codeKnown = true;
        }
    }
    c->late = !named;
    l->headerKnown = false;
    l->active = true;
    /* CRCs right: the polarity it was found with is the receiver's */
    l->demod.polarityKnown = true;
    l->demod.trusted = true;
    setLocked(l, true);
    emitCall(l, DPMR_CALL_START, false);
}

static void payloadFrame(struct dpmrLink *l, const struct nxdnFrame *f)
{
    const bool second = f->part != 0;
    const uint8_t *tch = &f->bits[DPMR_TCH_AT];
    const uint8_t *tchSoft = &f->soft[DPMR_TCH_AT];
    struct dpmrCch cch;

    if (!second) {
        l->pairSync = f->syncFound;
        l->firstOk = false;
        l->held = false;
        /* The end frame comes where the next FS2 would */
        if (!f->syncFound && l->active && isEnd(f->bits)) {
            release(l, true);
            return;
        }
    }

    bool ok = dpmr_cchDecode(&f->bits[DPMR_CCH_AT], &f->soft[DPMR_CCH_AT],
                             &cch)
           && ((cch.fn & 1) != 0) == second;
    if (ok)
        l->goodFrames++;
    else
        l->badFrames++;

    struct dpmrCall was = l->call;
    if (ok) {
        bool paired = second && l->firstOk && cch.fn == l->fn + 1;
        l->fn = cch.fn;
        l->call.mode = cch.mode;
        l->call.version = cch.version;
        l->call.format = cch.format;
        l->call.emergency = cch.emergency;
        l->call.scrambled = (cch.version == DPMR_V_MAKER);
        l->speech = hasSpeech(&cch);
        if (!second) {
            l->idHigh = cch.id;
            l->firstOk = true;
        } else if (paired) {
            setId(l, cch.fn == 3, ((uint32_t)l->idHigh << 12) | cch.id);
        }
        if (l->speech)
            checkVocoder(l, tch);
    } else {
        l->fn = (uint8_t)((l->fn + 1) & 3);
    }
    if (second) {
        int code = dpmr_channelCode(f->bits);
        if (code >= 0 && (ok || l->firstOk)) {
            l->call.code = (uint8_t)code;
            l->call.codeKnown = true;
        }
    }

    if (!l->active) {
        if (!second) {
            memcpy(l->heldBits, tch, sizeof(l->heldBits));
            memcpy(l->heldSoft, tchSoft, sizeof(l->heldSoft));
            l->held = true;
            return;
        }
        bool named = l->headerKnown
                  && l->demod.n - l->headerAt < (uint32_t)HEADER_RECENT;
        bool one = ok || l->firstOk;
        if (!one) {
            /* Noise, or not dPMR */
            release(l, false);
            return;
        }
        if (!(ok && l->firstOk) && !named && !l->lastPairOk) {
            l->lastPairOk = true;
            return;
        }
        openCall(l, named);
        if (l->held && l->speech)
            emitVoice(l, l->heldBits, l->heldSoft, (uint8_t)((l->fn + 3) & 3));
        l->held = false;
        if (l->speech)
            emitVoice(l, tch, tchSoft, l->fn);
        return;
    }

    if (memcmp(&was, &l->call, sizeof(was)) != 0)
        emitCall(l, DPMR_CALL_UPDATE, false);

    /* Past the end of a call that was not heard there is only noise: a frame
     * is played if something in its pair was right */
    if (ok || l->pairSync || (second && l->firstOk)) {
        l->lost = 0;
        if (l->speech)
            emitVoice(l, tch, tchSoft, l->fn);
    } else if (++l->lost >= DPMR_LINK_LOST_FRAMES) {
        release(l, false);
    }
}

void dpmrLink_frame(void *link, const struct nxdnFrame *f)
{
    struct dpmrLink *l = (struct dpmrLink *)link;

    if (f->header) {
        headerFrame(l, f);
        return;
    }
    if (l->goodFrames + l->badFrames == 0)
        l->error = f->error;
    else
        l->error = 0.8f * l->error + 0.2f * f->error;
    payloadFrame(l, f);
}

void dpmrLink_init(struct dpmrLink *l, dpmrLinkEventFn onEvent, void *user)
{
    memset(l, 0, sizeof(*l));
    nxdnDemod_init(&l->demod, dpmrLink_frame, l);
    nxdnDemod_setSync(&l->demod, &dpmrWords);
    l->onEvent = onEvent;
    l->user = user;
}

void dpmrLink_reset(struct dpmrLink *l)
{
    release(l, false);
}

void dpmrLink_process(struct dpmrLink *l, const int16_t *samples, unsigned n)
{
    bool wasLocked = nxdnDemod_locked(&l->demod);
    nxdnDemod_process(&l->demod, samples, n);

    /* The demodulator gave up (no FS2): the call ends */
    if (wasLocked && !nxdnDemod_locked(&l->demod) && l->active)
        release(l, false);
}
