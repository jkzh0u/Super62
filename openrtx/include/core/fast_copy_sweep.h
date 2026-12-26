/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAST_COPY_SWEEP_H
#define FAST_COPY_SWEEP_H

#include <stdbool.h>
#include <stdint.h>
#include "core/datatypes.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Fast copy of a DMR radio (core/fast_copy.h). The frequency counter reads
 * a TDMA signal wrong: it transmits in bursts of 27.5 ms every 60 ms, and
 * the counter's 0.2 s reading falls with the gaps. So DMR looks for the
 * radio by its signal strength instead: a coarse sweep of the band
 * outwards from where the radio is tuned, a closer look (the fine sweep)
 * around any step well above the noise, and the radio taken at once when
 * that look finds it strong (a radio right next to this one).
 *
 * A step read once can fall in a gap. Steps are read in groups: the
 * caller reads every step of the group over and over, a round at most
 * FCSWEEP_ROUND_US, for FCSWEEP_GROUP_MS, so each step is read at least
 * three times, less than a burst apart, over more than a gap: one of the
 * reads is inside a burst. The strongest reading of a step is its strength.
 * The group size follows the time a read takes, measured on each group.
 *
 * Coarse steps are FCSWEEP_STEP_HZ apart, each between two 12.5 kHz channels:
 * one pass hears every channel (fcSweep_passStart()). Steps twice as far
 * apart, the ones between on the next pass, took as long to hear them all,
 * and a radio keyed at the wrong moment waited two passes.
 */

/** Coarse step, with the receiver's 25 kHz filter, Hz */
#define FCSWEEP_STEP_HZ 25000u
/** Most steps in a group */
#define FCSWEEP_GROUP 16
/** Steps in a group before the time of a read is known */
#define FCSWEEP_GROUP_START 12
/** A round of the group (each step read once) at most this long: under a
 * burst (27.5 ms), us */
#define FCSWEEP_ROUND_US 22000u
/** A group is read for at least this long: three rounds of up to
 * FCSWEEP_ROUND_US, the reads of a step spanning at least 36 ms, more than
 * the gap between bursts (32.5 ms), ms */
#define FCSWEEP_GROUP_MS 58
/** A radio next to this one is at least this strong: taken at the end of a
 * pass if nothing stronger was found, dBm */
#define FCSWEEP_MIN_RSSI (-70)
/** A closer look finding a signal this strong ends the search at once: a
 * radio right next to this one, not a base station further off, dBm */
#define FCSWEEP_STRONG_RSSI (-55)
/*
 * What the C62 reads (log of 2026-12-24, a radio keyed next to it): 1.5 ms
 * after a retune, -98 to -106 dBm on its channel through the wide filter and
 * -139 through the narrow one, as with nothing there; staying on it, 0 to
 * +11 dBm. The signal strength comes up slowly. So a coarse step only says
 * that something is there; how strong it is takes staying on it for a burst
 * and a gap: a group of one step (FCSWEEP_VERIFY, FCSWEEP_FINE).
 */
/** A coarse step this far above the noise of its group is stayed on, dB */
#define FCSWEEP_HIT_DB 14
/** ... and at least this strong, as read right after the retune, dBm */
#define FCSWEEP_HIT_MIN_RSSI (-114)
/** Closer looks a pass, at most (base stations, other radios) */
#define FCSWEEP_PROBES 32
/** Fine step, with the 12.5 kHz filter, each stayed on, Hz */
#define FCSWEEP_FINE_STEP_HZ 6250u
/** The fine sweep goes this far either side of the step it looks at, Hz */
#define FCSWEEP_FINE_SPAN_HZ 25000u
/** Fine steps */
#define FCSWEEP_FINE_N ((2 * FCSWEEP_FINE_SPAN_HZ) / FCSWEEP_FINE_STEP_HZ + 1)
/** Fine steps this close to the strongest count as the channel, dB */
#define FCSWEEP_FINE_DB 3
/** All the fine steps within this of the strongest, dB: wider than a radio's
 * signal, television for one, and not taken ... */
#define FCSWEEP_FLAT_DB 8
/** ... unless it is this strong, dBm: a radio so close that the receiver may
 * hear it on all of them */
#define FCSWEEP_FLAT_MAX (-50)
/** Passes before a step that had no radio is looked at again */
#define FCSWEEP_REFUSE_PASSES 4
/** ... unless something this much stronger is read there: the radio keyed
 * since, dB */
#define FCSWEEP_REFUSE_DB 6
/** The frequency counter's reading this far outside the range searched is
 * still in it, Hz */
#define FCSWEEP_SLACK_HZ 5000u
/** The strongest fine step at an edge: the fine sweep moves there, at most
 * this many times */
#define FCSWEEP_CLIMBS 3
/** Known frequencies (the channel list's, the last one found) read before
 * the band */
#ifndef FCSWEEP_LIST_MAX /* Fewer on a radio short of RAM */
#define FCSWEEP_LIST_MAX 128
#endif
/** The first of them are read again after this many groups of the band (half
 * a second): the other radio may be keyed at any time */
#define FCSWEEP_HOT_EVERY 8
/** The noise floor before a group has measured it, dBm */
#define FCSWEEP_FLOOR_START (-130)

/** Frequencies left out of a search of all of them: broadcast FM, whose
 * stations are strong enough to be taken for the radio */
#define FCSWEEP_BCAST_LO 87500000u
#define FCSWEEP_BCAST_HI 108000000u

/** What a coarse step takes with nothing found, us: a group is read for
 * FCSWEEP_GROUP_MS and holds as many steps as fit in FCSWEEP_ROUND_US, about
 * 2 ms each on the C62 (radio_fastCopySweepRssi()) */
#define FCSWEEP_COST_US (FCSWEEP_GROUP_MS * 1000u / (FCSWEEP_ROUND_US / 2000u))

/** About what searching this width once takes, ms */
static inline uint32_t fcSweep_passMs(uint32_t width)
{
    return (width / FCSWEEP_STEP_HZ + 1u) * FCSWEEP_COST_US / 1000u;
}

/** A piece of a search of all frequencies */
struct fcSpan {
    uint32_t lo, hi; /**< Hz */
};
/** Pieces there are at most */
#define FCSWEEP_SPANS 6

/**
 * A search of all frequencies, in the order they are worth looking in: the
 * piece start is in, the radio's own bands, then the rest. One at a time, as
 * fcSweep_init() goes outwards from where it starts.
 *
 * @param lo, hi: all of it, Hz.
 * @param bands: the radio's own bands, Hz.
 * @return the number of pieces.
 */
static inline uint8_t fcSpans_all(struct fcSpan out[FCSWEEP_SPANS],
                                  uint32_t start, uint32_t lo, uint32_t hi,
                                  const struct fcSpan bands[2])
{
    const struct fcSpan all[FCSWEEP_SPANS] = {
        bands[0],
        bands[1],
        { bands[0].hi, bands[1].lo },
        { bands[1].hi, hi },
        { FCSWEEP_BCAST_HI, bands[0].lo },
        { lo, FCSWEEP_BCAST_LO },
    };
    uint8_t n = 0;
    int first = -1;
    for (int k = 0; k < FCSWEEP_SPANS && first < 0; k++)
        if (start >= all[k].lo && start <= all[k].hi)
            first = k;
    if (first >= 0)
        out[n++] = all[first];
    for (int k = 0; k < FCSWEEP_SPANS; k++)
        if (k != first && all[k].lo < all[k].hi)
            out[n++] = all[k];
    return n;
}

enum fcSweepPhase {
    FCSWEEP_COARSE,
    FCSWEEP_FINE,
    FCSWEEP_DONE,
    FCSWEEP_LIST, /**< The known frequencies first */
    FCSWEEP_VERIFY, /**< Staying on a step to read how strong it is */
};

/** What a fine sweep looks at, and what follows it */
enum fcSweepFineFrom {
    FCSWEEP_FROM_COARSE, /**< A coarse step: taken only if strong */
    FCSWEEP_FROM_FINAL,  /**< Known frequency, or the end of a pass: taken */
};

struct fcSweep {
    enum fcSweepPhase phase;
    uint32_t start;  /**< Where the coarse sweep starts, Hz */
    uint32_t lo, hi; /**< The band, Hz */
    /** All that is searched, of which lo to hi may be a piece: a known
     * frequency can be anywhere in it, Hz */
    uint32_t wholeLo, wholeHi;
    uint32_t i;      /**< Next coarse step number (0, +1, -1, +2, ...) */
    bool bandDone;   /**< The coarse steps have left the band both ways */

    /* The group being read */
    uint8_t n;                  /**< Steps in it */
    uint8_t groupN;             /**< Steps for the next group */
    uint32_t hz[FCSWEEP_GROUP]; /**< Their frequencies */
    rssi_t max[FCSWEEP_GROUP];  /**< Their strongest reading */
    uint16_t reads;             /**< Readings of the group so far */
    long long since;            /**< When it started */
    bool wide;                  /**< Read with the 25 kHz filter */
    rssi_t floor;               /**< Noise: the last coarse group's median */

    rssi_t best;                /**< Strongest coarse step this pass */
    uint32_t bestHz;
    uint16_t passes;            /**< Whole coarse passes with nothing found */
    uint32_t steps;             /**< Coarse steps read, all passes */

    /* Fine sweep */
    enum fcSweepFineFrom fineFrom;
    uint8_t climbs;             /**< Times it has moved */
    uint32_t fineLo;            /**< First fine step, Hz */
    uint8_t fineNext;           /**< Next fine step to put in a group */
    rssi_t fine[FCSWEEP_FINE_N];
    rssi_t finePeak;            /**< Strongest fine step of the last look */

    /* Closer looks of this pass that were not strong enough */
    uint8_t nProbed;
    /** Coarse steps where a look found no radio (television, one outside the
     * range): not looked at again for FCSWEEP_REFUSE_PASSES */
    uint32_t refused[FCSWEEP_PROBES];
    uint8_t nRefused;
    rssi_t refusedRssi[FCSWEEP_PROBES]; /**< What was read there, dBm */
    uint8_t refusedAt; /**< The next one to write over */
    rssi_t lookRssi; /**< The coarse reading the look is for, dBm */
    uint32_t lookHz; /**< The step the closer look is for, Hz */
    uint32_t probed[FCSWEEP_PROBES]; /**< Their centres, Hz */
    rssi_t candRssi;                 /**< The strongest of them, dBm */
    uint32_t candHz;

    uint32_t found;             /**< The frequency found, FCSWEEP_DONE */

    uint32_t list[FCSWEEP_LIST_MAX]; /**< Known frequencies, FCSWEEP_LIST */
    uint16_t nList;
    uint16_t listNext;               /**< Next one to put in a group */
    uint8_t sinceHot; /**< Groups of the band since the list was read */
    bool hot;         /**< FCSWEEP_LIST: only its first ones, in between */
};

/**
 * Coarse step i's offset from the start, in steps: 0, +1, -1, +2, -2...
 */
static inline int32_t fcSweep_offset(uint32_t i)
{
    return (i & 1u) ? (int32_t)((i + 1u) / 2u) : -(int32_t)(i / 2u);
}

/**
 * Where this pass's steps are centred. Between two 12.5 kHz channels, so that
 * either is well within the filter: centred on where the radio was tuned,
 * another could be half way between two steps on every pass. One pass in
 * four is half a step over, for a weaker radio on a channel between those
 * (6.25 kHz off).
 */
static inline uint32_t fcSweep_passStart(const struct fcSweep *s)
{
    uint32_t over = ((s->passes & 3u) == 3u) ? FCSWEEP_STEP_HZ / 2u : 0;
    uint32_t c = s->start / 12500u * 12500u + 6250u;
    if (c < s->lo || c > s->hi)
        c = s->start;
    return (c + over <= s->hi) ? c + over : c;
}

/**
 * The next coarse step in the band.
 *
 * @return false once both sides have left the band.
 */
static inline bool fcSweep_nextCoarse(struct fcSweep *s, uint32_t *hz)
{
    uint32_t c = fcSweep_passStart(s);
    for (;;) {
        int32_t off = fcSweep_offset(s->i);
        int64_t f = (int64_t)c + (int64_t)off * FCSWEEP_STEP_HZ;
        int64_t reach = (int64_t)((off < 0) ? -off : off) * FCSWEEP_STEP_HZ;
        if (reach > (int64_t)(c - s->lo) && reach > (int64_t)(s->hi - c))
            return false;
        s->i++;
        if (f >= (int64_t)s->lo && f <= (int64_t)s->hi) {
            *hz = (uint32_t)f;
            return true;
        }
    }
}

/**
 * @return how much of the band this coarse pass has covered, 0 to 100 (100
 * once narrowing down).
 */
static inline uint8_t fcSweep_percent(const struct fcSweep *s)
{
    if (s->phase == FCSWEEP_LIST && !s->hot)
        return 0;
    if (s->phase == FCSWEEP_DONE || s->bandDone)
        return 100;
    uint32_t c = fcSweep_passStart(s);
    uint32_t far = c - s->lo;
    if (s->hi - c > far)
        far = s->hi - c;
    if (far == 0)
        return 100;
    int32_t off = fcSweep_offset(s->i);
    uint32_t reach = (uint32_t)((off < 0) ? -off : off) * FCSWEEP_STEP_HZ;
    uint32_t p = (uint32_t)(((uint64_t)reach * 100u) / far);
    return (uint8_t)((p > 100u) ? 100u : p);
}

/** The first fine step within the range searched: they go past both ends */
static inline int fcSweep_fineFirst(const struct fcSweep *s)
{
    if (s->fineLo >= s->wholeLo)
        return 0;
    return (int)((s->wholeLo - s->fineLo + FCSWEEP_FINE_STEP_HZ / 2u)
                 / FCSWEEP_FINE_STEP_HZ);
}

/** The last one */
static inline int fcSweep_fineLast(const struct fcSweep *s)
{
    int n = (int)((s->wholeHi - s->fineLo + FCSWEEP_FINE_STEP_HZ / 2u)
                  / FCSWEEP_FINE_STEP_HZ);
    return (n < (int)FCSWEEP_FINE_N - 1) ? n : (int)FCSWEEP_FINE_N - 1;
}

/** The strongest fine step's index */
static inline int fcSweep_finePeakIndex(const struct fcSweep *s)
{
    int k = fcSweep_fineFirst(s);
    for (int j = k + 1; j <= fcSweep_fineLast(s); j++)
        if (s->fine[j] > s->fine[k])
            k = j;
    return k;
}

/**
 * The fine steps' centre: the middle of those within FCSWEEP_FINE_DB of the
 * strongest, next to it (a second signal further off is not averaged in).
 */
static inline uint32_t fcSweep_fineCentre(const struct fcSweep *s, bool *cut)
{
    int k = fcSweep_finePeakIndex(s);
    rssi_t m = s->fine[k];
    int a = k, b = k;
    while (a > 0 && s->fine[a - 1] >= m - FCSWEEP_FINE_DB)
        a--;
    while (b < (int)FCSWEEP_FINE_N - 1
           && s->fine[b + 1] >= m - FCSWEEP_FINE_DB)
        b++;
    /* It goes on past one end of the steps: this is not its middle */
    *cut = (a == 0) != (b == (int)FCSWEEP_FINE_N - 1);
    return s->fineLo + (uint32_t)(a + b) * FCSWEEP_FINE_STEP_HZ / 2u;
}

static inline void fcSweep_newGroup(struct fcSweep *s, long long now)
{
    for (int k = 0; k < FCSWEEP_GROUP; k++)
        s->max[k] = -200;
    s->reads = 0;
    s->since = now;
}

static inline uint8_t fcSweep_groupSize(const struct fcSweep *s)
{
    return (s->groupN >= 1 && s->groupN <= FCSWEEP_GROUP) ? s->groupN :
                                                            FCSWEEP_GROUP_START;
}

static inline void fcSweep_listGroup(struct fcSweep *s, long long now)
{
    uint8_t g = fcSweep_groupSize(s);
    s->wide = true;
    s->n = 0;
    while (s->n < g && s->listNext < s->nList)
        s->hz[s->n++] = s->list[s->listNext++];
    fcSweep_newGroup(s, now);
}

static inline void fcSweep_fineGroup(struct fcSweep *s, long long now)
{
    s->wide = false;
    s->hz[0] = s->fineLo + s->fineNext * FCSWEEP_FINE_STEP_HZ;
    s->fineNext++;
    s->n = 1;
    fcSweep_newGroup(s, now);
}

/**
 * Look closer around hz: the fine sweep.
 *
 * @param from: FCSWEEP_FROM_COARSE (taken only if strong, else the coarse
 * sweep goes on) or FCSWEEP_FROM_FINAL (taken).
 */
static inline void fcSweep_startFineAt(struct fcSweep *s, uint32_t hz,
                                       enum fcSweepFineFrom from,
                                       long long now)
{
    /* On the channels' raster */
    hz = (hz + FCSWEEP_FINE_STEP_HZ / 2u) / FCSWEEP_FINE_STEP_HZ
       * FCSWEEP_FINE_STEP_HZ;
    s->phase = FCSWEEP_FINE;
    s->fineFrom = from;
    s->climbs = 0;
    s->fineLo = hz - FCSWEEP_FINE_SPAN_HZ;
    s->fineNext = 0;
    fcSweep_fineGroup(s, now);
}

/** Stay on a step where something was heard */
static inline void fcSweep_startVerify(struct fcSweep *s, uint32_t hz,
                                       rssi_t rssi, long long now)
{
    s->phase = FCSWEEP_VERIFY;
    s->lookHz = hz;
    s->lookRssi = rssi;
    s->hz[0] = hz;
    s->n = 1;
    s->wide = true;
    fcSweep_newGroup(s, now);
}

/** The fine sweep around the strongest coarse step, then taken */
static inline void fcSweep_startFine(struct fcSweep *s, long long now)
{
    s->lookHz = s->bestHz;
    s->lookRssi = FCSWEEP_HIT_MIN_RSSI;
    fcSweep_startFineAt(s, s->bestHz, FCSWEEP_FROM_FINAL, now);
}

static inline void fcSweep_coarseGroup(struct fcSweep *s, long long now);

/** A coarse pass is over: the best look taken, or another pass */
static inline void fcSweep_endPass(struct fcSweep *s, long long now)
{
    if (s->candRssi >= FCSWEEP_MIN_RSSI) {
        s->phase = FCSWEEP_DONE;
        s->found = s->candHz;
        return;
    }
    /* Nothing on the whole band: again, half a step over */
    s->passes++;
    if (s->passes % FCSWEEP_REFUSE_PASSES == 0)
        s->nRefused = 0;
    s->i = 0;
    s->bandDone = false;
    s->best = -200;
    s->bestHz = s->start;
    s->nProbed = 0;
    s->candRssi = -200;
    s->candHz = 0;
    fcSweep_coarseGroup(s, now);
}

/** The next coarse group; when the band is done, the end of the pass */
static inline void fcSweep_coarseGroup(struct fcSweep *s, long long now)
{
    uint8_t g = fcSweep_groupSize(s);
    if (s->nList > 0 && ++s->sinceHot > FCSWEEP_HOT_EVERY) {
        s->sinceHot = 0;
        s->phase = FCSWEEP_LIST;
        s->hot = true;
        s->listNext = 0;
        fcSweep_listGroup(s, now);
        return;
    }
    s->phase = FCSWEEP_COARSE;
    s->wide = true;
    s->n = 0;
    while (s->n < g && !s->bandDone) {
        if (fcSweep_nextCoarse(s, &s->hz[s->n]))
            s->n++;
        else
            s->bandDone = true;
    }
    fcSweep_newGroup(s, now);
    if (s->n == 0)
        fcSweep_endPass(s, now);
}

/**
 * Start a sweep: then read the group (fcSweep_read()) and end the call
 * (fcSweep_endCall()) on each call.
 *
 * @param start: where to start, Hz (the radio's frequency).
 * @param lo, hi: the band, Hz.
 */
static inline void fcSweep_init(struct fcSweep *s, uint32_t start, uint32_t lo,
                                uint32_t hi, long long now)
{
    if (start < lo)
        start = lo;
    if (start > hi)
        start = hi;
    s->phase = FCSWEEP_COARSE;
    s->start = start;
    s->lo = s->wholeLo = lo;
    s->hi = s->wholeHi = hi;
    s->i = 0;
    s->bandDone = false;
    s->groupN = FCSWEEP_GROUP_START;
    s->floor = FCSWEEP_FLOOR_START;
    s->best = -200;
    s->bestHz = start;
    s->passes = 0;
    s->steps = 0;
    s->finePeak = -200;
    s->nProbed = 0;
    s->nRefused = 0;
    s->refusedAt = 0;
    s->lookRssi = -200;
    s->lookHz = start;
    s->candRssi = -200;
    s->candHz = 0;
    s->found = 0;
    s->nList = 0;
    s->listNext = 0;
    s->sinceHot = 0;
    s->hot = false;
    fcSweep_coarseGroup(s, now);
}

/**
 * On to another piece, after fcSweep_init(): as it, but the known
 * frequencies stay. Later passes: odd ones half a step over.
 */
static inline void fcSweep_initPass(struct fcSweep *s, uint32_t start,
                                    uint32_t lo, uint32_t hi, uint16_t passes,
                                    long long now)
{
    uint32_t wholeLo = (s->wholeLo < lo) ? s->wholeLo : lo;
    uint32_t wholeHi = (s->wholeHi > hi) ? s->wholeHi : hi;
    uint16_t nList = s->nList;
    uint8_t sinceHot = s->sinceHot;
    uint8_t nRefused = s->nRefused, refusedAt = s->refusedAt;
    fcSweep_init(s, start, lo, hi, now);
    s->wholeLo = wholeLo;
    s->wholeHi = wholeHi;
    s->nList = nList;
    s->listNext = nList;
    s->sinceHot = sinceHot;
    s->nRefused = nRefused;
    s->refusedAt = refusedAt;
    if (passes == 0)
        return;
    s->passes = passes;
    s->i = 0;
    s->bandDone = false;
    fcSweep_coarseGroup(s, now);
}

/**
 * After fcSweep_init(): a known frequency to read before the band (in the
 * band, once each, up to FCSWEEP_LIST_MAX).
 */
static inline void fcSweep_addKnown(struct fcSweep *s, uint32_t hz)
{
    if (hz < s->lo || hz > s->hi || s->nList >= FCSWEEP_LIST_MAX)
        return;
    for (uint16_t i = 0; i < s->nList; i++)
        if (s->list[i] == hz)
            return;
    s->list[s->nList++] = hz;
}

/**
 * After the known frequencies are added: read them first, then the band.
 */
static inline void fcSweep_startList(struct fcSweep *s, long long now)
{
    if (s->nList == 0)
        return;
    /* The band from its first step again, after them */
    s->i = 0;
    s->bandDone = false;
    s->phase = FCSWEEP_LIST;
    s->hot = false;
    s->listNext = 0;
    fcSweep_listGroup(s, now);
}

/**
 * At the start of each call, before reading: a group not read yet starts
 * its time now. Made at the end of the call before, its time would have
 * run through the sleep between calls, and it would be read once only.
 */
static inline void fcSweep_beginCall(struct fcSweep *s, long long now)
{
    if (s->reads == 0)
        s->since = now;
}

/**
 * The strength read on step k of the group (s->hz[k], with s->wide).
 */
static inline void fcSweep_read(struct fcSweep *s, int k, rssi_t rssi)
{
    if (rssi > s->max[k])
        s->max[k] = rssi;
    if (s->reads < UINT16_MAX)
        s->reads++;
}

/** The median of the group's readings: its noise floor */
static inline rssi_t fcSweep_groupMedian(const struct fcSweep *s)
{
    rssi_t v[FCSWEEP_GROUP];
    int n = s->n;
    for (int k = 0; k < n; k++) {
        rssi_t x = s->max[k];
        int j = k;
        while (j > 0 && v[j - 1] > x) {
            v[j] = v[j - 1];
            j--;
        }
        v[j] = x;
    }
    return v[n / 2];
}

/** Whether a look at this coarse step found no radio */
static inline bool fcSweep_refusedAt(const struct fcSweep *s, uint32_t hz,
                                     rssi_t rssi)
{
    for (uint8_t j = 0; j < s->nRefused; j++)
        if (s->refused[j] == hz
            && rssi <= s->refusedRssi[j] + FCSWEEP_REFUSE_DB)
            return true;
    return false;
}

/** No radio at the step looked at */
static inline void fcSweep_refuse(struct fcSweep *s)
{
    uint8_t j = 0;
    while (j < s->nRefused && s->refused[j] != s->lookHz)
        j++;
    if (j == s->nRefused) {
        if (s->nRefused < FCSWEEP_PROBES) {
            s->nRefused++;
        } else {
            j = s->refusedAt;
            s->refusedAt = (uint8_t)((j + 1u) % FCSWEEP_PROBES);
        }
    }
    s->refused[j] = s->lookHz;
    s->refusedRssi[j] = s->lookRssi;
}

/** As strong on all the fine steps: nothing a radio sends */
static inline bool fcSweep_flat(const struct fcSweep *s, rssi_t top)
{
    if (top >= FCSWEEP_FLAT_MAX)
        return false;
    for (int j = 0; j < (int)FCSWEEP_FINE_N; j++)
        if (s->fine[j] < top - FCSWEEP_FLAT_DB)
            return false;
    return true;
}

/** The strongest step, k, is at an end of the range, and it gets stronger
 * past it: a transmitter outside */
static inline bool fcSweep_outside(const struct fcSweep *s, int k)
{
    rssi_t more = s->fine[k] + FCSWEEP_FINE_DB;
    return (k == fcSweep_fineLast(s) && k + 1 < (int)FCSWEEP_FINE_N
            && s->fine[k + 1] > more)
        || (k == fcSweep_fineFirst(s) && k > 0 && s->fine[k - 1] > more);
}

static inline void fcSweep_goOn(struct fcSweep *s, long long now);

/** A fine sweep is complete: move, take it, or go back to the coarse one */
static inline bool fcSweep_endFine(struct fcSweep *s, long long now)
{
    int k = fcSweep_finePeakIndex(s);
    rssi_t m = s->fine[k];
    s->finePeak = m;
    /* The strongest at an edge, clearly above the middle: the signal's
     * middle is further that way (a flat top, a receiver overloaded, is
     * not followed) */
    bool low = (k <= 1) && (s->fineLo > s->wholeLo);
    bool high = (k >= (int)FCSWEEP_FINE_N - 2);
    bool above = m > s->fine[FCSWEEP_FINE_N / 2] + FCSWEEP_FINE_DB;
    if ((low || high) && above && s->climbs < FCSWEEP_CLIMBS
        && m >= FCSWEEP_MIN_RSSI) {
        uint8_t climbs = (uint8_t)(s->climbs + 1);
        uint32_t at = s->fineLo + (uint32_t)k * FCSWEEP_FINE_STEP_HZ;
        fcSweep_startFineAt(s, at, s->fineFrom, now);
        s->climbs = climbs;
        return false;
    }
    bool cut;
    uint32_t centre = fcSweep_fineCentre(s, &cut);
    if (cut && s->climbs < FCSWEEP_CLIMBS && m >= FCSWEEP_MIN_RSSI
        && centre >= s->wholeLo && centre <= s->wholeHi) {
        uint8_t climbs = (uint8_t)(s->climbs + 1);
        fcSweep_startFineAt(s, centre, s->fineFrom, now);
        s->climbs = climbs;
        return false;
    }
    /* Still stronger that way after all the moves: a radio close by, heard
     * this far off its frequency. Not here: the coarse sweep gets to it */
    bool slope = (low || high) && above;
    if (slope || fcSweep_flat(s, m) || fcSweep_outside(s, k)) {
        if (s->nProbed < FCSWEEP_PROBES)
            s->probed[s->nProbed++] = centre;
        fcSweep_refuse(s);
        if (s->fineFrom == FCSWEEP_FROM_FINAL || s->bestHz == s->lookHz) {
            s->best = -200;
            s->bestHz = s->start;
        }
        fcSweep_goOn(s, now);
        return s->phase == FCSWEEP_DONE;
    }
    if (s->fineFrom == FCSWEEP_FROM_FINAL || m >= FCSWEEP_STRONG_RSSI) {
        s->phase = FCSWEEP_DONE;
        s->found = centre;
        return true;
    }
    /* Not strong enough to be the radio next to this one: kept in case
     * nothing better turns up, and the coarse sweep goes on */
    fcSweep_refuse(s);
    if (m > s->candRssi) {
        s->candRssi = m;
        s->candHz = centre;
    }
    if (s->nProbed < FCSWEEP_PROBES)
        s->probed[s->nProbed++] = centre;
    fcSweep_goOn(s, now);
    return s->phase == FCSWEEP_DONE;
}

/** The strongest step of the group with something on it, -1 for none. The
 * ones found to be no radio are passed over */
static inline int fcSweep_groupTop(const struct fcSweep *s)
{
    int top = -1;
    for (int k = 0; k < s->n; k++)
        if (s->max[k] >= FCSWEEP_HIT_MIN_RSSI
            && s->max[k] >= s->floor + FCSWEEP_HIT_DB
            && !fcSweep_refusedAt(s, s->hz[k], s->max[k])
            && (top < 0 || s->max[k] > s->max[top]))
            top = k;
    return top;
}

/** After a look, or a group with nothing: the rest of the list, the band */
static inline void fcSweep_goOn(struct fcSweep *s, long long now)
{
    if (!s->hot && s->listNext < s->nList) {
        s->phase = FCSWEEP_LIST;
        fcSweep_listGroup(s, now);
        return;
    }
    if (s->hot) {
        s->hot = false;
        s->listNext = s->nList;
    }
    if (s->bandDone)
        fcSweep_endPass(s, now);
    else
        fcSweep_coarseGroup(s, now);
}

/**
 * After reading the group once: once it has been read long enough, the
 * next group.
 *
 * @return true when the sweep is done (s->found).
 */
static inline bool fcSweep_endCall(struct fcSweep *s, long long now)
{
    if (s->phase == FCSWEEP_DONE)
        return true;
    if (now - s->since < FCSWEEP_GROUP_MS)
        return false;

    /* The size of the next groups, from the time a read took: a round
     * within FCSWEEP_ROUND_US */
    if (s->reads > 0 && s->n >= 4 && now > s->since) {
        uint32_t us = (uint32_t)((now - s->since) * 1000) / s->reads;
        uint32_t g = (us > 0) ? FCSWEEP_ROUND_US / us : FCSWEEP_GROUP;
        if (g < 4)
            g = 4;
        if (g > FCSWEEP_GROUP)
            g = FCSWEEP_GROUP;
        s->groupN = (uint8_t)g;
    }

    if (s->phase == FCSWEEP_VERIFY) {
        rssi_t m = s->max[0];
        if (m > s->best) {
            s->best = m;
            s->bestHz = s->hz[0];
        }
        if (m >= FCSWEEP_MIN_RSSI) {
            fcSweep_startFineAt(s, s->hz[0], FCSWEEP_FROM_COARSE, now);
            return false;
        }
        /* A station further off: not again for a while */
        fcSweep_refuse(s);
        fcSweep_goOn(s, now);
        return s->phase == FCSWEEP_DONE;
    }

    if (s->phase == FCSWEEP_LIST) {
        int top = fcSweep_groupTop(s);
        if (top >= 0) {
            fcSweep_startVerify(s, s->hz[top], s->max[top], now);
            return false;
        }
        fcSweep_goOn(s, now);
        return s->phase == FCSWEEP_DONE;
    }

    if (s->phase == FCSWEEP_FINE) {
        for (int k = 0; k < s->n; k++)
            s->fine[(s->hz[k] - s->fineLo) / FCSWEEP_FINE_STEP_HZ] = s->max[k];
        if (s->fineNext < FCSWEEP_FINE_N) {
            fcSweep_fineGroup(s, now);
            return false;
        }
        return fcSweep_endFine(s, now);
    }

    /* Coarse: the strongest step, against the group's noise */
    s->steps += s->n;
    if (s->n >= 4)
        s->floor = fcSweep_groupMedian(s);
    int top = fcSweep_groupTop(s);
    if (top >= 0) {
        fcSweep_startVerify(s, s->hz[top], s->max[top], now);
        return false;
    }
    fcSweep_goOn(s, now);
    return s->phase == FCSWEEP_DONE;
}

#ifdef __cplusplus
}
#endif

#endif /* FAST_COPY_SWEEP_H */
