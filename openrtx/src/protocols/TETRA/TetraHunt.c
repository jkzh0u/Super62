/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/TETRA/TetraHunt.h"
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

void tetraHunt_stop(struct tetraHunt *h)
{
    h->phase = TETRA_HUNT_IDLE;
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
        case TETRA_HUNT_TRY:
            return (uint8_t)(80 + 20 * h->trying / (h->nCand ? h->nCand : 1));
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

    if (h->nCand < TETRA_HUNT_MAX_CANDIDATES) {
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

static void recordNet(struct tetraHunt *h, uint16_t mcc, uint16_t mnc,
                      uint32_t freq, int rssi)
{
    for (unsigned i = 0; i < h->nNets; i++) {
        if (h->net[i].mcc == mcc && h->net[i].mnc == mnc) {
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
    h->nNets++;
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

static struct tetraHuntStep nextCandidate(struct tetraHunt *h)
{
    struct tetraHuntStep s = { TETRA_HUNT_NONE, 0 };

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
            if (h->refining >= h->nCand) {
                sortCandidates(h);
                h->phase = TETRA_HUNT_TRY;
                h->trying = 0;
                h->tunePending = true;
                return s;
            }
            s.action = TETRA_HUNT_PROBE;
            s.freq = h->cand[h->refining].freq
                   + (uint32_t)((int)h->refinePoint - TETRA_HUNT_REFINE_STEPS)
                         * TETRA_HUNT_RASTER_HZ;
            return s;

        case TETRA_HUNT_TRY: {
            if (h->tunePending) {
                h->tunePending = false;
                h->tuned = now;
                s.action = TETRA_HUNT_TUNE;
                s.freq = h->cand[h->trying].freq;
                return s;
            }
            long long since = now - h->tuned;
            if (since >= TETRA_HUNT_SETTLE_MS && locked && cell) {
                recordNet(h, mcc, mnc, h->cand[h->trying].freq, rssi);
                if (h->mode == TETRA_HUNT_AROUND
                    && (h->wantMcc == 0
                        || (mcc == h->wantMcc && mnc == h->wantMnc))) {
                    h->found = h->cand[h->trying].freq;
                    sortNets(h);
                    h->phase = TETRA_HUNT_FINISHED;
                    s.action = TETRA_HUNT_DONE;
                    return s;
                }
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
        h->next += TETRA_HUNT_STEP_HZ;
    } else if (h->phase == TETRA_HUNT_REFINE) {
        h->refineFreq[h->refinePoint] = freq;
        h->refineRssi[h->refinePoint] = (int16_t)rssi;
        h->refinePoint++;
        if (h->refinePoint >= TETRA_HUNT_REFINE_POINTS) {
            refineDone(h);
            h->refining++;
            h->refinePoint = 0;
        }
    }
}
