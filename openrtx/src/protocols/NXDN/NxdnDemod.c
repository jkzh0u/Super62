/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <math.h>
#include <string.h>
#include "protocols/NXDN/NxdnDemod.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define SPS_48 NXDN_DEMOD_SPS
#define SPS_96 (NXDN_DEMOD_SPS / 2)
#define TAPS NXDN_DEMOD_RRC_TAPS
#define TAPS_96 ((TAPS + 1) / 2)
#define MASK (NXDN_DEMOD_RING - 1)
#define FSW NXDN_FSW_SYMBOLS
#define SYNC_MAX NXDN_DEMOD_SYNC_MAX

/*
 * Sync search. The FSW is short (10 symbols): unlocked, a match must be
 * close, and the frame after it must have its own where expected for the
 * lock to hold (the link layer drops a lock whose frames do not decode)
 */
#define SEARCH_SCORE 0.92f    /* Correlation to start a candidate, unlocked */
#define SEARCH_RESIDUAL 0.22f /* RMS misfit / level, unlocked */
/* NXDN96 meets its FSW up to half a sample off its centre: looser to start a
 * candidate, which must pass the limits above on its centre */
#define SEARCH_SCORE_96 0.8f
#define SEARCH_RESIDUAL_96 0.6f
#define TRACK_SCORE 0.7f
#define TRACK_RESIDUAL 0.45f
/* A better peak is looked for during one symbol */
#define WINDOW_48 6 /* Samples around the expected FSW, locked */
#define WINDOW_96 3

/* Bit reliability scale, as DMR's: 1/3 of the outer level gives 216 */
#define SOFT_SCALE 648.0f

/*
 * DC tracking across a frame, after its FSW: each symbol's distance from
 * the level it was decided as moves the DC this much of the way. The C62's
 * discriminator DC wanders within 80 ms (DMR's demod tracks it the same
 * way). Kept within DC_TRACK_SPAN of the outer level from the FSW's DC, so
 * that wrong decisions in noise cannot walk it away.
 */
#ifndef DC_TRACK
#define DC_TRACK 0.15f
#endif
/* NXDN96: about the same in time, its symbols half as long */
#define DC_TRACK_96 0.08f
#define DC_TRACK_SPAN 0.5f

/* NXDN96's filter is every second tap: the same shape in symbols, at half
 * the samples per symbol, its gain put back */
static float rxTaps[TAPS];
static float rxGain96;
static bool ready;

/* The FSW, -3 +1 -3 +3 -3 -3 +3 +3 -1 +3, in units of the outer level */
static const float fsw[FSW] = { -1.0f, 1.0f / 3, -1.0f, 1.0f,      -1.0f,
                                -1.0f, 1.0f,     1.0f,  -1.0f / 3, 1.0f };
static const struct nxdnSyncWords nxdnWords = { fsw, FSW, 1, NULL, 0, 0 };

/*
 * The receive filter of NXDN TS 1-A 3.5: the root raised cosine H(f)
 * (roll-off 0.2) times D(f) = pi f T / sin(pi f T), from its inverse
 * Fourier transform (T = 1, H zero from f = 0.6). Transmitters send H(f)
 * times sin(pi f T) / (pi f T): together a raised cosine. A root raised
 * cosine alone left up to a third of the outer level of intersymbol
 * interference on such a signal (tests/unit/nxdn_rx.cpp). MMDVM and
 * dsd-neo receive the same way.
 */
#define RX_STEPS 240

static void initTables(void)
{
    const float pi = 3.14159265f;
    float hd[RX_STEPS];

    if (ready)
        return;

    for (int k = 0; k < RX_STEPS; k++) {
        float f = ((float)k + 0.5f) * 0.6f / RX_STEPS;
        float h = (f <= 0.4f) ? 1.0f : cosf(pi * (f - 0.4f) / 0.4f);
        hd[k] = h * pi * f / sinf(pi * f);
    }
    float sum = 0;
    for (int i = 0; i <= TAPS / 2; i++) {
        float t = (float)(TAPS / 2 - i) / SPS_48, h = 0;
        for (int k = 0; k < RX_STEPS; k++)
            h += hd[k] * cosf(2.0f * pi * ((float)k + 0.5f) * 0.6f
                              / RX_STEPS * t);
        rxTaps[i] = h;
        rxTaps[TAPS - 1 - i] = h;
    }
    for (int i = 0; i < TAPS; i++)
        sum += rxTaps[i];
    for (int i = 0; i < TAPS; i++)
        rxTaps[i] /= sum;
    sum = 0;
    for (int i = 0; i < TAPS; i += 2)
        sum += rxTaps[i];
    rxGain96 = 1.0f / sum;

    ready = true;
}

static void prepareFit(struct nxdnSyncFit *s, const float *u, uint8_t n)
{
    s->u = u;
    s->n = n;
    if (u == NULL || n == 0)
        return;
    float m = 0;
    for (int j = 0; j < n; j++)
        m += u[j];
    s->mean = m / n;
    float v = 0;
    for (int j = 0; j < n; j++)
        v += (u[j] - s->mean) * (u[j] - s->mean);
    s->var = v;
}

static inline float at(const struct nxdnDemod *d, uint32_t i)
{
    return d->ring[i & MASK];
}

/** Samples per symbol */
static inline unsigned spsOf(const struct nxdnDemod *d)
{
    return (d->rate == NXDN_RATE_96) ? SPS_96 : SPS_48;
}

/** Samples around the expected FSW, locked */
static inline unsigned windowOf(const struct nxdnDemod *d)
{
    return (d->rate == NXDN_RATE_96) ? WINDOW_96 : WINDOW_48;
}

/** The weights of four samples (from the one before) for the value frac of
 * a sample after the second: a cubic through them */
static void weights(float frac, float w[4])
{
    float f = frac;
    w[0] = -f * (f - 1.0f) * (f - 2.0f) / 6.0f;
    w[1] = (f + 1.0f) * (f - 1.0f) * (f - 2.0f) / 2.0f;
    w[2] = -(f + 1.0f) * f * (f - 2.0f) / 2.0f;
    w[3] = (f + 1.0f) * f * (f - 1.0f) / 6.0f;
}

static inline float between(const struct nxdnDemod *d, uint32_t i,
                            const float w[4])
{
    return w[0] * at(d, i - 1) + w[1] * at(d, i) + w[2] * at(d, i + 1)
         + w[3] * at(d, i + 2);
}

static inline bool after(uint32_t a, uint32_t b)
{
    return (int32_t)(a - b) > 0;
}

struct fit {
    float score;    /* Correlation, signed: < 0 inverted */
    float level;    /* Outer level, signed like score */
    float dc;
    float residual; /* RMS misfit / |level| */
};

/** Least squares fit of a sync word's symbol values: y = dc + level * u */
static struct fit fitValues(const struct nxdnSyncFit *s, const float *y)
{
    struct fit r = { 0, 0, 0, 1 };
    const int n = s->n;
    float sy = 0;

    for (int j = 0; j < n; j++)
        sy += y[j];
    float my = sy / n, syy = 0, suy = 0;
    for (int j = 0; j < n; j++) {
        float dy = y[j] - my;
        syy += dy * dy;
        suy += (s->u[j] - s->mean) * dy;
    }
    if (syy <= 0)
        return r;

    r.score = suy / sqrtf(syy * s->var);
    r.level = suy / s->var;
    r.dc = my - r.level * s->mean;
    float e = 0;
    for (int j = 0; j < n; j++) {
        float m = y[j] - (r.dc + r.level * s->u[j]);
        e += m * m;
    }
    r.residual = (r.level != 0) ? sqrtf(e / n) / fabsf(r.level) : 1;
    return r;
}

/** Fit of a sync word ending at sample end */
static struct fit fitAt(const struct nxdnDemod *d, const struct nxdnSyncFit *s,
                        uint32_t end)
{
    const unsigned sps = spsOf(d), n = s->n;
    float y[SYNC_MAX];

    for (unsigned j = 0; j < n; j++)
        y[j] = at(d, end - (n - 1 - j) * sps);
    return fitValues(s, y);
}

/** Fit of the FSW ending at sample end */
static struct fit fitFsw(const struct nxdnDemod *d, uint32_t end)
{
    return fitAt(d, &d->sync, end);
}

/**
 * NXDN96: five samples per symbol are too few to sample on the nearest one
 * (up to a tenth of a symbol off). Where between the samples the FSW just
 * found at syncAt is centred, from the fitted level there and either side
 * of it, and its level and DC there (peakLevel, peakDc: left as they are if
 * it cannot tell).
 *
 * @param cur: the newest sample.
 * @return the fit there.
 */
static struct fit refine(struct nxdnDemod *d, uint32_t cur)
{
    struct fit here = fitFsw(d, d->syncAt);
    d->frac = 0;
    if (after(d->syncAt + 2, cur))
        return here;

    float before = fabsf(fitFsw(d, d->syncAt - 1).level);
    float centre = fabsf(here.level);
    float behind = fabsf(fitFsw(d, d->syncAt + 1).level);
    float curve = before - 2.0f * centre + behind;
    if (curve >= 0)
        return here;
    float frac = 0.5f * (before - behind) / curve;
    if (frac > 0.5f)
        frac = 0.5f;
    else if (frac < -0.5f)
        frac = -0.5f;

    float w[4], y[SYNC_MAX];
    const unsigned n = d->sync.n;
    weights(frac, w);
    for (unsigned j = 0; j < n; j++)
        y[j] = between(d, d->syncAt - (n - 1 - j) * SPS_96, w);
    struct fit f = fitValues(&d->sync, y);
    if ((f.score < 0) != d->inverted)
        return here;
    d->frac = frac;
    d->peakLevel = fabsf(f.level);
    d->peakDc = f.dc;
    return f;
}

static uint8_t reliability(float distance)
{
    float r = distance * SOFT_SCALE;
    return (r >= 255.0f) ? 255 : (uint8_t)r;
}

/**
 * Slice symbols into d->frame: count of them, the first 'sync' ones a sync
 * word whose last symbol is centred at 'end'.
 *
 * @param fitted: the DC was fitted on that sync word, so it is followed only
 * after it; false if the word is not in this frame.
 * @return the DC at the end.
 */
static float slice(struct nxdnDemod *d, uint32_t end, int sync, int count,
                   float level, float fswDc, bool inverted, bool fitted)
{
    struct nxdnFrame *f = &d->frame;
    float inv = inverted ? -1.0f : 1.0f;
    float err = 0;

    const bool fast = (d->rate == NXDN_RATE_96);
    const int sps = (int)spsOf(d);
    const float track = fast ? DC_TRACK_96 : DC_TRACK;
    float w[4];
    weights(d->frac, w);

    const float span = DC_TRACK_SPAN * level;
    float dc = fswDc;
    for (int k = 0; k < count; k++) {
        uint32_t i = end + (uint32_t)((k - (sync - 1)) * sps);
        float x = fast ? between(d, i, w) : at(d, i);
        float v = inv * (x - dc) / level;
        uint8_t sign = (v < 0) ? 1 : 0;
        uint8_t outer = (fabsf(v) > 2.0f / 3.0f) ? 1 : 0;
        float ideal = (outer ? 1.0f : 1.0f / 3.0f) * (sign ? -1.0f : 1.0f);

        /* 01 is +3, 00 +1, 10 -1, 11 -3: the sign, then outer or not */
        f->bits[2 * k] = sign;
        f->bits[2 * k + 1] = outer;
        f->soft[2 * k] = reliability(fabsf(v));
        f->soft[2 * k + 1] = reliability(fabsf(fabsf(v) - 2.0f / 3.0f));
        err += (v - ideal) * (v - ideal);

        /* After the FSW, whose DC is fitted: follow the DC */
        if (k >= sync || !fitted) {
            dc += track * ((x - dc) - inv * ideal * level);
            if (dc > fswDc + span)
                dc = fswDc + span;
            else if (dc < fswDc - span)
                dc = fswDc - span;
        }
    }
    f->level = level;
    f->dc = fswDc;
    f->error = sqrtf(err / (float)count);
    f->inverted = inverted;
    return dc;
}

/** Slice the frame whose FSW ends at d->syncAt, and hand it over */
static void emitFrame(struct nxdnDemod *d)
{
    struct nxdnFrame *f = &d->frame;

    if (d->level <= 0)
        return;

    /* The next frame starts from where it ended (its FSW refines it) */
    d->dc = slice(d, d->syncAt, d->sync.n, NXDN_FRAME_SYMBOLS, d->level,
                  d->dc, d->inverted, d->part == 0);

    f->syncFound = d->syncFound;
    f->syncScore = d->syncFound ? d->syncScore : 0;
    f->index = d->frames++;
    f->part = d->part;
    f->header = false;

    if (d->onFrame != NULL)
        d->onFrame(d->user, f);
}

static void setWords(struct nxdnDemod *d, const struct nxdnSyncWords *words)
{
    d->words = words;
    prepareFit(&d->sync, words->frame, words->frameSymbols);
    prepareFit(&d->headerSync, words->header, words->headerSymbols);
}

void nxdnDemod_init(struct nxdnDemod *d, nxdnDemodFrameFn onFrame, void *user)
{
    initTables();
    memset(d, 0, sizeof(*d));
    setWords(d, &nxdnWords);
    d->onFrame = onFrame;
    d->user = user;
}

void nxdnDemod_reset(struct nxdnDemod *d)
{
    nxdnDemodFrameFn fn = d->onFrame;
    void *user = d->user;
    bool inverted = d->inverted;
    bool polarityKnown = d->polarityKnown;
    uint8_t rate = d->rate;
    const struct nxdnSyncWords *words = d->words;

    nxdnDemod_init(d, fn, user);
    d->rate = rate;
    setWords(d, words);
    d->inverted = inverted;
    d->polarityKnown = polarityKnown;
}

void nxdnDemod_setRate(struct nxdnDemod *d, enum nxdnRate rate)
{
    d->rate = (uint8_t)rate;
    nxdnDemod_reset(d);
}

void nxdnDemod_setSync(struct nxdnDemod *d, const struct nxdnSyncWords *words)
{
    d->words = words;
    nxdnDemod_reset(d);
}

bool nxdnDemod_locked(const struct nxdnDemod *d)
{
    return d->locked;
}

/**
 * Look for the header's sync word at the newest sample, and hand the header
 * over once it is all in. Beside the search for the frames' own: a header
 * needs no lock, and does not make one.
 */
static void searchHeader(struct nxdnDemod *d, uint32_t cur)
{
    const uint32_t sps = SPS_48;
    const struct nxdnSyncWords *w = d->words;

    if (cur < (uint32_t)(w->headerSymbols * sps + TAPS))
        return;

    /* Either sign: dPMR's packet data header has the word inverted, so the
     * link layer's CRC tells which it is */
    struct fit f = fitAt(d, &d->headerSync, cur);
    if (fabsf(f.score) >= SEARCH_SCORE && f.residual <= SEARCH_RESIDUAL
        && (d->headerLevel <= 0 || after(cur, d->headerAt + sps)
            || fabsf(f.level) > d->headerLevel)) {
        d->headerLevel = fabsf(f.level);
        d->headerScore = fabsf(f.score);
        d->headerDc = f.dc;
        d->headerAt = cur;
        d->headerInverted = (f.score < 0);
        return;
    }
    if (d->headerLevel <= 0
        || cur != d->headerAt
                      + (uint32_t)(w->headerLength - w->headerSymbols) * sps)
        return;

    struct nxdnFrame *h = &d->frame;
    memset(h->bits, 0, sizeof(h->bits));
    memset(h->soft, 0, sizeof(h->soft));
    slice(d, d->headerAt, w->headerSymbols, w->headerLength, d->headerLevel,
          d->headerDc, d->headerInverted, true);
    h->syncFound = true;
    h->syncScore = d->headerScore;
    h->index = d->frames;
    h->part = 0;
    h->header = true;
    d->headerLevel = 0;
    if (d->onFrame != NULL)
        d->onFrame(d->user, h);
}

/** Unlocked: look for the FSW, either sign, at the newest sample */
static void search(struct nxdnDemod *d, uint32_t cur)
{
    if (cur < (uint32_t)(d->sync.n * SPS_48 + TAPS))
        return;

    const bool fast = (d->rate == NXDN_RATE_96);
    const float minScore = fast ? SEARCH_SCORE_96 : SEARCH_SCORE;
    const float maxResidual = fast ? SEARCH_RESIDUAL_96 : SEARCH_RESIDUAL;

    struct fit f = fitFsw(d, cur);
    /* Once a frame decoded, the polarity is the receiver's: noise matching
     * the FSW the other way round is not looked at */
    bool rightSign = !d->polarityKnown || ((f.score < 0) == d->inverted);
    if (rightSign && fabsf(f.score) >= minScore && f.residual <= maxResidual) {
        if (!d->candidate) {
            d->candidate = true;
            d->candidateEnd = cur + spsOf(d);
            d->peakLevel = 0;
        }
        /* The eye's centre: where the fitted level is highest */
        if (fabsf(f.level) > d->peakLevel) {
            d->peakLevel = fabsf(f.level);
            d->syncAt = cur;
            d->syncScore = fabsf(f.score);
            d->level = fabsf(f.level);
            d->dc = f.dc;
            d->inverted = (f.score < 0);
        }
    }

    if (d->candidate && !after(d->candidateEnd, cur)) {
        if (fast) {
            /* Two samples after the best are needed to centre it */
            if (after(d->syncAt + 2, cur))
                return;
            d->candidate = false;
            d->peakDc = d->dc;
            struct fit r = refine(d, cur);
            if (fabsf(r.score) < SEARCH_SCORE || r.residual > SEARCH_RESIDUAL)
                return;
            d->syncScore = fabsf(r.score);
            d->level = d->peakLevel;
            d->dc = d->peakDc;
        }
        d->candidate = false;
        d->locked = true;
        d->trusted = false;
        d->syncFound = true;
        d->decided = true;
        d->missed = 0;
        d->frames = 0;
        d->part = 0;
        d->peakLevel = 0;
    }
}

/** Locked: refine the timing at the expected FSW */
static void track(struct nxdnDemod *d, uint32_t cur)
{
    const unsigned window = windowOf(d);
    if (d->decided || after(d->syncAt - window, cur))
        return;

    struct fit f = fitFsw(d, cur);
    bool rightSign = (f.score < 0) == d->inverted;
    if (rightSign && fabsf(f.score) >= TRACK_SCORE
        && f.residual <= TRACK_RESIDUAL && fabsf(f.level) > d->peakLevel) {
        d->peakLevel = fabsf(f.level);
        d->peakScore = fabsf(f.score);
        d->peakDc = f.dc;
        d->peakAt = cur;
    }

    if (cur != d->syncAt + window)
        return;

    d->decided = true;
    if (d->peakLevel > 0) {
        d->syncAt = d->peakAt;
        if (d->rate == NXDN_RATE_96)
            refine(d, cur);
        d->syncFound = true;
        d->syncScore = d->peakScore;
        /* The level and DC smoothed a little: 10 symbols are few */
        d->level = 0.7f * d->peakLevel + 0.3f * d->level;
        d->dc = 0.7f * d->peakDc + 0.3f * d->dc;
        d->missed = 0;
    } else {
        d->syncFound = false;
        d->missed++;
        /* NXDN96: noise took for the FSW: the second frame has none. A call
         * starts with one 40 ms header, so back to the search at once */
        if (d->rate == NXDN_RATE_96 && !d->trusted)
            d->locked = false;
    }
    d->peakLevel = 0;
    d->peakScore = 0;
}

void nxdnDemod_process(struct nxdnDemod *d, const int16_t *samples, unsigned n)
{
    const bool fast = (d->rate == NXDN_RATE_96);
    const unsigned sps = spsOf(d);
    /* The interpolation reads two samples past a frame's last symbol */
    const uint32_t ahead = fast ? 2 : 0;
    const unsigned missedMax = (fast ? 2 * NXDN_DEMOD_MISSED :
                                       NXDN_DEMOD_MISSED)
                             / d->words->every;

    for (unsigned s = 0; s < n; s++) {
        if (!d->havePending) {
            d->pending = (float)samples[s];
            d->havePending = true;
            continue;
        }
        d->havePending = false;
        float x0 = 0.5f * (d->pending + (float)samples[s]);

        const unsigned taps = fast ? TAPS_96 : TAPS;
        d->in[d->inPos] = x0;
        d->in[d->inPos + taps] = x0;
        d->inPos = (d->inPos + 1) % taps;
        const float *x = &d->in[d->inPos];
        float y = 0;
        if (fast) {
            for (int i = 0; i < TAPS_96; i++)
                y += rxTaps[2 * i] * x[i];
            y *= rxGain96;
        } else {
            for (int i = 0; i < TAPS; i++)
                y += rxTaps[i] * x[i];
        }

        uint32_t cur = d->n++;
        d->ring[cur & MASK] = y;

        if (d->words->header != NULL && !(d->locked && d->trusted))
            searchHeader(d, cur);

        if (!d->locked) {
            search(d, cur);
            if (!d->locked)
                continue;
        } else {
            track(d, cur);
            if (!d->locked)
                continue;
        }

        uint32_t end = d->syncAt
                     + (uint32_t)(NXDN_FRAME_SYMBOLS - d->sync.n) * sps
                     + ahead;
        if (cur == end) {
            emitFrame(d);
            if (d->missed >= missedMax) {
                d->locked = false;
                d->candidate = false;
            } else {
                d->syncAt += NXDN_FRAME_SYMBOLS * sps;
                d->syncFound = false;
                /* A frame that has no sync word is cut where it should be */
                d->part = (uint8_t)((d->part + 1) % d->words->every);
                d->decided = (d->part != 0);
            }
        }
    }
}
