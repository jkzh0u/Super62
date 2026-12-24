/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/TETRA/TetraHunt.h"
#include <stdio.h>
#include <string.h>

/* The TETRA bands the C62 receives, Hz (the 800 MHz ones it does not) */
static const struct {
    uint32_t lo;
    uint32_t hi;
} bands[TETRA_HUNT_RANGES] = {
    { 380000000u, 400000000u },
    { 410000000u, 430000000u },
    { 450000000u, 470000000u },
};

bool tetraHunt_inBands(uint32_t f)
{
    for (unsigned i = 0; i < TETRA_HUNT_RANGES; i++) {
        if (f >= bands[i].lo && f <= bands[i].hi)
            return true;
    }
    return false;
}

/*
 * The grid sits on 12.5 kHz above a multiple of 25 kHz, where the offset
 * carriers of the networks seen (422.6875, 423.4875) are; the ones on the
 * 25 kHz multiples lie between two grid points, and are found by the
 * refinement.
 */
static uint32_t firstGrid(uint32_t lo)
{
    uint32_t f = lo - lo % TETRA_HUNT_STEP_HZ + TETRA_HUNT_STEP_HZ / 2;
    if (f < lo)
        f += TETRA_HUNT_STEP_HZ;
    return f;
}

/**
 * The grid frequency after f. A typed range is measured at both its limits
 * too, on the grid or not.
 */
static uint32_t nextGrid(const struct tetraHunt *h, uint32_t f)
{
    if (h->mode != TETRA_HUNT_RANGE)
        return f + TETRA_HUNT_STEP_HZ;
    uint32_t hi = h->hi[h->range];
    if (f >= hi)
        return hi + 1;
    uint32_t next = firstGrid(f + 1);
    return next < hi ? next : hi;
}

static void addRange(struct tetraHunt *h, uint32_t lo, uint32_t hi)
{
    if (lo >= hi || h->nRanges >= TETRA_HUNT_RANGES)
        return;
    h->lo[h->nRanges] = lo;
    h->hi[h->nRanges] = hi;
    uint32_t first = firstGrid(lo);
    if (first <= hi)
        h->points += (hi - first) / TETRA_HUNT_STEP_HZ + 1;
    h->nRanges++;
}

void tetraHunt_start(struct tetraHunt *h, enum tetraHuntMode mode,
                     uint32_t centre, uint32_t span, uint16_t wantMcc,
                     uint16_t wantMnc)
{
    memset(h, 0, sizeof(*h));
    h->mode = mode;
    h->maxCand = (mode == TETRA_HUNT_AROUND) ? TETRA_HUNT_AROUND_CANDIDATES
                                             : TETRA_HUNT_MAX_CANDIDATES;
    h->wantMcc = wantMcc;
    h->wantMnc = wantMnc;

    if (mode == TETRA_HUNT_AROUND && tetraHunt_inBands(centre)) {
        uint32_t lo = (centre > span) ? centre - span : 0;
        uint32_t hi = centre + span;
        for (unsigned i = 0; i < TETRA_HUNT_RANGES; i++) {
            uint32_t a = lo > bands[i].lo ? lo : bands[i].lo;
            uint32_t b = hi < bands[i].hi ? hi : bands[i].hi;
            addRange(h, a, b);
        }
    } else {
        for (unsigned i = 0; i < TETRA_HUNT_RANGES; i++)
            addRange(h, bands[i].lo, bands[i].hi);
    }

    if (h->nRanges == 0) {
        h->phase = TETRA_HUNT_FINISHED;
        return;
    }
    h->next = firstGrid(h->lo[0]);
    h->phase = TETRA_HUNT_SWEEP;
}

void tetraHunt_startRange(struct tetraHunt *h, uint32_t lo, uint32_t hi)
{
    memset(h, 0, sizeof(*h));
    h->mode = TETRA_HUNT_RANGE;
    h->maxCand = TETRA_HUNT_MAX_CANDIDATES;

    if (lo > hi) {
        uint32_t t = lo;
        lo = hi;
        hi = t;
    }
    if (lo < TETRA_HUNT_RX_MIN_HZ)
        lo = TETRA_HUNT_RX_MIN_HZ;
    if (hi > TETRA_HUNT_RX_MAX_HZ)
        hi = TETRA_HUNT_RX_MAX_HZ;
    lo += (TETRA_HUNT_RASTER_HZ - lo % TETRA_HUNT_RASTER_HZ)
        % TETRA_HUNT_RASTER_HZ;
    hi -= hi % TETRA_HUNT_RASTER_HZ;
    if (lo >= hi) {
        h->phase = TETRA_HUNT_FINISHED;
        return;
    }

    h->lo[0] = lo;
    h->hi[0] = hi;
    h->nRanges = 1;
    /* The limits, and the grid between them */
    h->points = 2;
    uint32_t first = firstGrid(lo + 1);
    if (first < hi)
        h->points += (hi - 1 - first) / TETRA_HUNT_STEP_HZ + 1;
    h->next = lo;
    h->phase = TETRA_HUNT_SWEEP;
}

bool tetraHunt_range(uint32_t from, uint32_t to, uint32_t centre,
                     uint32_t span, uint32_t *lo, uint32_t *hi)
{
    uint32_t a, b;

    if (from != 0 && to != 0) {
        a = from < to ? from : to;
        b = from < to ? to : from;
    } else if (from != 0) {
        a = from;
        b = from + 2 * span;
    } else if (to != 0) {
        a = to > 2 * span ? to - 2 * span : 0;
        b = to;
    } else {
        a = centre > span ? centre - span : 0;
        b = centre + span;
        for (unsigned i = 0; i < TETRA_HUNT_RANGES; i++) {
            if (centre < bands[i].lo || centre > bands[i].hi)
                continue;
            if (a < bands[i].lo)
                a = bands[i].lo;
            if (b > bands[i].hi)
                b = bands[i].hi;
        }
    }
    if (a < TETRA_HUNT_RX_MIN_HZ)
        a = TETRA_HUNT_RX_MIN_HZ;
    if (b > TETRA_HUNT_RX_MAX_HZ)
        b = TETRA_HUNT_RX_MAX_HZ;
    *lo = a;
    *hi = b;
    return b > a && b - a >= TETRA_HUNT_MIN_RANGE_HZ;
}

void tetraHunt_estimate(uint32_t width, unsigned *least, unsigned *most)
{
    uint32_t sweep = (width / TETRA_HUNT_STEP_HZ + 1) * TETRA_HUNT_POINT_MS;
    uint32_t peaks = width / TETRA_HUNT_MIN_SPACING_HZ + 1;
    if (peaks > TETRA_HUNT_MAX_CANDIDATES)
        peaks = TETRA_HUNT_MAX_CANDIDATES;
    uint32_t tries = peaks * (TETRA_HUNT_REFINE_POINTS * TETRA_HUNT_POINT_MS
                              + TETRA_HUNT_CAND_MS);
    *least = (sweep + 999) / 1000;
    *most = (sweep + tries + 999) / 1000;
}

void tetraHunt_stop(struct tetraHunt *h)
{
    h->phase = TETRA_HUNT_IDLE;
}

void tetraHunt_mainCarrier(struct tetraHunt *h, uint32_t hz, uint16_t la)
{
    h->mainHz = hz;
    h->mainLa = la;
}

void tetraHunt_skip(struct tetraHunt *h, const uint32_t *freq, unsigned n)
{
    if (n > TETRA_HUNT_MAX_SKIP)
        n = TETRA_HUNT_MAX_SKIP;
    for (unsigned i = 0; i < n; i++)
        h->skip[i] = freq[i];
    h->nSkip = (uint8_t)n;
}

bool tetraHunt_active(const struct tetraHunt *h)
{
    return h->phase != TETRA_HUNT_IDLE && h->phase != TETRA_HUNT_FINISHED;
}

uint32_t tetraHunt_found(const struct tetraHunt *h)
{
    return h->found;
}

uint8_t tetraHunt_percent(const struct tetraHunt *h)
{
    switch (h->phase) {
        case TETRA_HUNT_SWEEP:
            return h->points ? (uint8_t)((uint64_t)h->pointsDone * 70
                                         / h->points) : 0;
        case TETRA_HUNT_REFINE:
            return (uint8_t)(70 + 10 * h->refining
                                  / (h->nCand ? h->nCand : 1));
        case TETRA_HUNT_TRY: {
            /* Each try in time, so that it moves while one waits */
            long long t = (h->tunePending && h->alt == 0)
                        ? 0 : h->now - h->candStart;
            if (t < 0)
                t = 0;
            if (t > TETRA_HUNT_CAND_MS)
                t = TETRA_HUNT_CAND_MS;
            long long done = (long long)h->trying * TETRA_HUNT_CAND_MS + t;
            long long all = (long long)(h->nCand ? h->nCand : 1)
                          * TETRA_HUNT_CAND_MS;
            return (uint8_t)(80 + 19 * done / all);
        }
        case TETRA_HUNT_FINISHED:
            return 100;
        default:
            return 0;
    }
}

/* ---- sweep ---- */

/** Keep a peak among the candidates: the strongest, 50 kHz apart */
static void addCandidate(struct tetraHunt *h, uint32_t freq, int rssi)
{
    if (rssi < TETRA_HUNT_MIN_DBM)
        return;
    for (unsigned i = 0; i < h->nSkip; i++) {
        uint32_t d = (freq > h->skip[i]) ? freq - h->skip[i]
                                         : h->skip[i] - freq;
        if (d < TETRA_HUNT_SKIP_HZ)
            return;
    }

    /* Next to one already kept: the stronger of the two */
    for (unsigned i = 0; i < h->nCand; i++) {
        uint32_t d = (freq > h->cand[i].freq) ? freq - h->cand[i].freq
                                              : h->cand[i].freq - freq;
        if (d < TETRA_HUNT_MIN_SPACING_HZ) {
            if (rssi > h->cand[i].rssi) {
                h->cand[i].freq = freq;
                h->cand[i].rssi = (int16_t)rssi;
            }
            return;
        }
    }

    if (h->nCand < h->maxCand) {
        h->cand[h->nCand].freq = freq;
        h->cand[h->nCand].rssi = (int16_t)rssi;
        h->nCand++;
        return;
    }

    /* Full: replace the weakest, if this is stronger */
    unsigned weak = 0;
    for (unsigned i = 1; i < h->nCand; i++) {
        if (h->cand[i].rssi < h->cand[weak].rssi)
            weak = i;
    }
    if (rssi > h->cand[weak].rssi) {
        h->cand[weak].freq = freq;
        h->cand[weak].rssi = (int16_t)rssi;
    }
}

/** A grid point is a peak when it is not below the one before and above the
 * one after (a flat top counts once) */
static void gridPoint(struct tetraHunt *h, uint32_t freq, int rssi)
{
    h->sum += rssi;
    h->count++;
    h->pointsDone++;

    if (h->nWin == 3) {
        h->win[0] = h->win[1];
        h->win[1] = h->win[2];
        h->winFreq[0] = h->winFreq[1];
        h->winFreq[1] = h->winFreq[2];
        h->nWin = 2;
    }
    h->win[h->nWin] = (int16_t)rssi;
    h->winFreq[h->nWin] = freq;
    h->nWin++;

    if (h->nWin == 3 && h->win[1] >= h->win[0] && h->win[1] > h->win[2])
        addCandidate(h, h->winFreq[1], h->win[1]);
    /* A peak at the first point, the limit typed, has none before it */
    if (h->mode == TETRA_HUNT_RANGE && h->nWin == 2 && h->pointsDone == 2
        && h->win[0] > h->win[1])
        addCandidate(h, h->winFreq[0], h->win[0]);
}

/** The window's end: a peak at the last point of a range has no point
 * after it */
static void rangeEnd(struct tetraHunt *h)
{
    if (h->nWin >= 2 && h->win[h->nWin - 1] >= h->win[h->nWin - 2])
        addCandidate(h, h->winFreq[h->nWin - 1], h->win[h->nWin - 1]);
    else if (h->nWin == 1)
        addCandidate(h, h->winFreq[0], h->win[0]);
    h->nWin = 0;
}

static void sweepDone(struct tetraHunt *h)
{
    /* Peaks well above the average of the grid only */
    int avg = h->count ? (int)(h->sum / (int32_t)h->count) : 0;
    unsigned k = 0;
    for (unsigned i = 0; i < h->nCand; i++) {
        if (h->cand[i].rssi >= avg + TETRA_HUNT_PROMINENCE_DB)
            h->cand[k++] = h->cand[i];
    }
    h->nCand = (uint8_t)k;
    if (k == 0) {
        h->phase = TETRA_HUNT_FINISHED;
        return;
    }
    h->phase = TETRA_HUNT_REFINE;
    h->refining = 0;
    h->refinePoint = 0;
}

/* ---- refinement ---- */

/** A typed range is neither measured nor tuned outside its limits */
static bool outside(const struct tetraHunt *h, uint32_t f)
{
    return h->mode == TETRA_HUNT_RANGE && (f < h->lo[0] || f > h->hi[0]);
}

/** The point of the refinement measured next */
static uint32_t refineAt(const struct tetraHunt *h)
{
    return h->cand[h->refining].freq
         + (uint32_t)((int)h->refinePoint - TETRA_HUNT_REFINE_STEPS)
               * TETRA_HUNT_RASTER_HZ;
}

static void refineDone(struct tetraHunt *h)
{
    /* The middle of the points within 1 dB of the strongest: the filter is
     * as wide as a channel, so several read alike around the carrier */
    int best = h->refineRssi[0];
    for (unsigned i = 1; i < TETRA_HUNT_REFINE_POINTS; i++) {
        if (h->refineRssi[i] > best)
            best = h->refineRssi[i];
    }
    int a = -1, b = -1;
    for (int i = 0; i < (int)TETRA_HUNT_REFINE_POINTS; i++) {
        if (h->refineRssi[i] >= best - 1) {
            if (a < 0)
                a = i;
            b = i;
        }
    }
    h->cand[h->refining].freq = h->refineFreq[(a + b) / 2];
    h->cand[h->refining].rssi = (int16_t)best;
}

static void refineTake(struct tetraHunt *h, uint32_t freq, int rssi)
{
    h->refineFreq[h->refinePoint] = freq;
    h->refineRssi[h->refinePoint] = (int16_t)rssi;
    h->refinePoint++;
    if (h->refinePoint >= TETRA_HUNT_REFINE_POINTS) {
        refineDone(h);
        h->refining++;
        h->refinePoint = 0;
    }
}

static void sortCandidates(struct tetraHunt *h)
{
    for (unsigned i = 1; i < h->nCand; i++) {
        struct tetraHuntCandidate c = h->cand[i];
        unsigned j = i;
        while (j > 0 && h->cand[j - 1].rssi < c.rssi) {
            h->cand[j] = h->cand[j - 1];
            j--;
        }
        h->cand[j] = c;
    }

    /* Two peaks that refined to one carrier */
    unsigned k = 0;
    for (unsigned i = 0; i < h->nCand; i++) {
        bool same = false;
        for (unsigned j = 0; j < k; j++) {
            uint32_t d = (h->cand[i].freq > h->cand[j].freq)
                       ? h->cand[i].freq - h->cand[j].freq
                       : h->cand[j].freq - h->cand[i].freq;
            if (d < TETRA_HUNT_MIN_SPACING_HZ)
                same = true;
        }
        if (!same)
            h->cand[k++] = h->cand[i];
    }
    h->nCand = (uint8_t)k;
}

/* ---- trying ---- */

/** A cell heard: once per network and location area, its strongest */
static void recordNet(struct tetraHunt *h, uint16_t mcc, uint16_t mnc,
                      uint32_t freq, int rssi, uint16_t la)
{
    for (unsigned i = 0; i < h->nNets; i++) {
        if (h->net[i].mcc == mcc && h->net[i].mnc == mnc
            && h->net[i].la == la) {
            if (rssi > h->net[i].rssi) {
                h->net[i].freq = freq;
                h->net[i].rssi = (int16_t)rssi;
            }
            return;
        }
    }
    if (h->nNets >= TETRA_HUNT_MAX_NETS)
        return;
    h->net[h->nNets].mcc = mcc;
    h->net[h->nNets].mnc = mnc;
    h->net[h->nNets].freq = freq;
    h->net[h->nNets].rssi = (int16_t)rssi;
    h->net[h->nNets].la = la;
    h->nNets++;
}

void tetraHunt_addNet(struct tetraHunt *h, uint16_t mcc, uint16_t mnc,
                      uint32_t freq, int rssi, uint16_t la)
{
    recordNet(h, mcc, mnc, freq, rssi, la);
}

static void sortNets(struct tetraHunt *h)
{
    for (unsigned i = 1; i < h->nNets; i++) {
        struct tetraHuntNet n = h->net[i];
        unsigned j = i;
        while (j > 0 && h->net[j - 1].rssi < n.rssi) {
            h->net[j] = h->net[j - 1];
            j--;
        }
        h->net[j] = n;
    }
}

/** Where the candidate is tried now: its peak, or a raster step aside */
static uint32_t tryFreq(const struct tetraHunt *h)
{
    uint32_t f = h->cand[h->trying].freq;
    if (h->alt == 1)
        return f - TETRA_HUNT_RASTER_HZ;
    if (h->alt == 2)
        return f + TETRA_HUNT_RASTER_HZ;
    return f;
}

static struct tetraHuntStep nextCandidate(struct tetraHunt *h)
{
    struct tetraHuntStep s = { TETRA_HUNT_NONE, 0 };

    h->alt = 0;
    h->trying++;
    if (h->trying >= h->nCand) {
        sortNets(h);
        h->phase = TETRA_HUNT_FINISHED;
        s.action = TETRA_HUNT_DONE;
        return s;
    }
    h->tunePending = true;
    return s;
}

struct tetraHuntStep tetraHunt_tick(struct tetraHunt *h, long long now,
                                    bool locked, bool cell, uint16_t mcc,
                                    uint16_t mnc, int rssi)
{
    struct tetraHuntStep s = { TETRA_HUNT_NONE, 0 };

    h->now = now;
    switch (h->phase) {
        case TETRA_HUNT_SWEEP:
            while (h->range < h->nRanges && h->next > h->hi[h->range]) {
                rangeEnd(h);
                h->range++;
                if (h->range < h->nRanges)
                    h->next = firstGrid(h->lo[h->range]);
            }
            if (h->range >= h->nRanges) {
                sweepDone(h);
                if (h->phase == TETRA_HUNT_FINISHED)
                    s.action = TETRA_HUNT_DONE;
                return s;
            }
            s.action = TETRA_HUNT_PROBE;
            s.freq = h->next;
            return s;

        case TETRA_HUNT_REFINE:
            while (h->refining < h->nCand && outside(h, refineAt(h)))
                refineTake(h, refineAt(h), INT16_MIN);
            if (h->refining >= h->nCand) {
                sortCandidates(h);
                h->phase = TETRA_HUNT_TRY;
                h->trying = 0;
                h->alt = 0;
                h->tunePending = true;
                return s;
            }
            s.action = TETRA_HUNT_PROBE;
            s.freq = refineAt(h);
            return s;

        case TETRA_HUNT_TRY: {
            if (h->tunePending) {
                h->tunePending = false;
                h->tuned = now;
                if (h->alt == 0)
                    h->candStart = now;
                h->sawLock = false;
                h->mainHz = 0;
                h->mainLa = 0;
                s.action = TETRA_HUNT_TUNE;
                s.freq = tryFreq(h);
                return s;
            }
            long long since = now - h->tuned;
            if (since >= TETRA_HUNT_SETTLE_MS && locked)
                h->sawLock = true;
            if (since >= TETRA_HUNT_SETTLE_MS && locked && cell) {
                uint32_t at = h->mainHz ? h->mainHz : tryFreq(h);
                recordNet(h, mcc, mnc, at, rssi, h->mainHz ? h->mainLa : 0);
                if (h->mode == TETRA_HUNT_AROUND
                    && (h->wantMcc == 0
                        || (mcc == h->wantMcc && mnc == h->wantMnc))) {
                    h->found = at;
                    sortNets(h);
                    h->phase = TETRA_HUNT_FINISHED;
                    s.action = TETRA_HUNT_DONE;
                    return s;
                }
                return nextCandidate(h);
            }
            /* No lock soon: a raster step either side, then not a TETRA
             * carrier */
            long long lockMs = h->alt ? TETRA_HUNT_ALT_LOCK_MS
                                      : TETRA_HUNT_LOCK_MS;
            if (!h->sawLock && since >= lockMs) {
                do
                    h->alt++;
                while (h->alt <= 2 && outside(h, tryFreq(h)));
                if (h->alt <= 2) {
                    h->tunePending = true;
                    return s;
                }
                /* Not TETRA: passed over in the next hunts */
                if (h->nFailed < TETRA_HUNT_MAX_CANDIDATES)
                    h->failed[h->nFailed++] = h->cand[h->trying].freq;
                return nextCandidate(h);
            }
            if (since >= TETRA_HUNT_TRY_MS)
                return nextCandidate(h);
            return s;
        }

        case TETRA_HUNT_FINISHED:
            s.action = TETRA_HUNT_DONE;
            return s;

        default:
            return s;
    }
}

void tetraHunt_probed(struct tetraHunt *h, uint32_t freq, int rssi)
{
    if (h->phase == TETRA_HUNT_SWEEP) {
        gridPoint(h, freq, rssi);
        h->next = nextGrid(h, h->next);
    } else if (h->phase == TETRA_HUNT_REFINE) {
        refineTake(h, freq, rssi);
    }
}

void tetraHunt_historyAdd(struct tetraHuntHistory *h,
                          const struct tetraHuntSeen *s)
{
    /* The same cell: taken out, to go in first */
    unsigned n = h->n;
    for (unsigned i = 0; i < n; i++) {
        const struct tetraHuntSeen *e = &h->e[i];
        if (e->mcc == s->mcc && e->mnc == s->mnc && e->la == s->la
            && e->freq == s->freq) {
            memmove(&h->e[i], &h->e[i + 1], (n - i - 1) * sizeof(h->e[0]));
            n--;
            break;
        }
    }
    if (n >= TETRA_HUNT_HISTORY)
        n = TETRA_HUNT_HISTORY - 1;
    memmove(&h->e[1], &h->e[0], n * sizeof(h->e[0]));
    h->e[0] = *s;
    h->n = (uint8_t)(n + 1);
}

/*
 * Countries of the mobile country codes (ITU-T E.212): the ones with TETRA
 * networks, and their neighbours. A code and the ones after it (UK 234-235).
 */
static const struct {
    uint16_t mcc;
    uint8_t more; /* Codes after mcc of the same country */
    char name[12];
} countries[] = {
    { 202, 0, "Greece" },      { 204, 0, "Netherlands" },
    { 206, 0, "Belgium" },     { 208, 0, "France" },
    { 214, 0, "Spain" },       { 216, 0, "Hungary" },
    { 219, 0, "Croatia" },     { 220, 0, "Serbia" },
    { 222, 0, "Italy" },       { 226, 0, "Romania" },
    { 228, 0, "Switzerland" }, { 230, 0, "Czechia" },
    { 231, 0, "Slovakia" },    { 232, 0, "Austria" },
    { 234, 1, "UK" },          { 238, 0, "Denmark" },
    { 240, 0, "Sweden" },      { 242, 0, "Norway" },
    { 244, 0, "Finland" },     { 246, 0, "Lithuania" },
    { 247, 0, "Latvia" },      { 248, 0, "Estonia" },
    { 250, 0, "Russia" },      { 255, 0, "Ukraine" },
    { 257, 0, "Belarus" },     { 260, 0, "Poland" },
    { 262, 0, "Germany" },     { 268, 0, "Portugal" },
    { 270, 0, "Luxembourg" },  { 272, 0, "Ireland" },
    { 274, 0, "Iceland" },     { 278, 0, "Malta" },
    { 280, 0, "Cyprus" },      { 284, 0, "Bulgaria" },
    { 286, 0, "Turkey" },      { 293, 0, "Slovenia" },
    { 302, 0, "Canada" },      { 310, 6, "USA" },
    { 334, 0, "Mexico" },      { 404, 1, "India" },
    { 420, 0, "S. Arabia" },   { 424, 0, "UAE" },
    { 425, 0, "Israel" },      { 427, 0, "Qatar" },
    { 440, 1, "Japan" },       { 450, 0, "S. Korea" },
    { 454, 0, "Hong Kong" },   { 460, 0, "China" },
    { 466, 0, "Taiwan" },      { 502, 0, "Malaysia" },
    { 505, 0, "Australia" },   { 510, 0, "Indonesia" },
    { 515, 0, "Philippines" }, { 520, 0, "Thailand" },
    { 525, 0, "Singapore" },   { 530, 0, "N. Zealand" },
    { 602, 0, "Egypt" },       { 655, 0, "S. Africa" },
    { 722, 0, "Argentina" },   { 724, 0, "Brazil" },
    { 730, 0, "Chile" },       { 732, 0, "Colombia" },
};

const char *tetraHunt_country(uint16_t mcc)
{
    for (unsigned i = 0; i < sizeof(countries) / sizeof(countries[0]); i++) {
        if (mcc >= countries[i].mcc
            && mcc <= countries[i].mcc + countries[i].more)
            return countries[i].name;
    }
    return NULL;
}

/* The four-letter forms of the names longer than TETRA_COUNTRY_SHORT_MAX */
static const struct {
    const char *name;
    const char *abbr;
} countryAbbr[] = {
    { "Netherlands", "NETH" },
    { "Switzerland", "SWIZ" },
    { "Luxembourg", "LUXB" },
    { "Lithuania", "LITH" },
    { "Portugal", "PORT" },
    { "Bulgaria", "BULG" },
    { "Slovenia", "SLVN" },
    { "Slovakia", "SLVK" },
    { "S. Arabia", "SAUD" },
    { "S. Korea", "SKOR" },
    { "Hong Kong", "HKNG" },
    { "Malaysia", "MALY" },
    { "Indonesia", "INDO" },
    { "Philippines", "PHIL" },
    { "Thailand", "THAI" },
    { "Singapore", "SING" },
    { "N. Zealand", "NZLD" },
    { "S. Africa", "SAFR" },
    { "Argentina", "ARGE" },
    { "Colombia", "COLO" },
    { "Australia", "AUST" },
};

const char *tetraHunt_countryShort(uint16_t mcc)
{
    const char *name = tetraHunt_country(mcc);

    if (name == NULL || strlen(name) <= TETRA_COUNTRY_SHORT_MAX)
        return name;
    for (unsigned i = 0; i < sizeof(countryAbbr) / sizeof(countryAbbr[0]); i++) {
        if (strcmp(countryAbbr[i].name, name) == 0)
            return countryAbbr[i].abbr;
    }
    return name;
}

void tetraHunt_cellText(uint16_t mcc, uint16_t mnc, uint16_t la, uint8_t hide,
                        char *buf, size_t len)
{
    const char *country = tetraHunt_countryShort(mcc);
    size_t n = 0;

    if (buf == NULL || len == 0)
        return;
    buf[0] = '\0';

    /* Nothing left to show: the location area anyway */
    if ((hide & TETRA_CELL_HIDE_ALL) == TETRA_CELL_HIDE_ALL)
        hide &= (uint8_t)~TETRA_CELL_HIDE_LA;

    bool mncOnly = (hide & TETRA_CELL_NET_MNC) && !(hide & TETRA_CELL_HIDE_NET);
    bool showCountry = !(hide & TETRA_CELL_HIDE_COUNTRY) && country != NULL
                    && !mncOnly;

    if (showCountry) {
        int w = snprintf(buf + n, len - n, "%s", country);
        if (w > 0)
            n += ((size_t)w < len - n) ? (size_t)w : len - n - 1;
    }
    if (!(hide & TETRA_CELL_HIDE_NET)) {
        int w;
        if (showCountry || mncOnly)
            w = snprintf(buf + n, len - n, "%s%u", n ? " " : "", mnc);
        else
            w = snprintf(buf + n, len - n, "%s%u-%u", n ? " " : "", mcc, mnc);
        if (w > 0)
            n += ((size_t)w < len - n) ? (size_t)w : len - n - 1;
    }
    if (!(hide & TETRA_CELL_HIDE_LA))
        snprintf(buf + n, len - n, "%sLA %u", n ? " " : "", la);
}
