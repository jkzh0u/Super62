/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The VFO scan's sweep over a range of frequencies, the arithmetic of it with
 * no hardware so that it can be tested on the host. scan_look.c runs it.
 *
 * Coarse: with the widest receive filter (+-9 kHz) one reading covers all the
 * steps within SCAN_SWEEP_SPAN_HZ, tuned in the middle of them: two channels
 * of 12.5 kHz, three of 5 or 6.25 kHz. Most readings are noise, and the sweep
 * goes on. Fine: where there is something, each of those steps is read with
 * the narrow filter and a longer settling, to find which one it is, and then
 * its neighbours, to tell a station from
 * - a strong one next to it (leak): a neighbour much stronger, or readings
 *   that keep rising that way;
 * - something wider than a channel (television, broadcast FM): as strong on
 *   all sides.
 */

#ifndef SCAN_SWEEP_H
#define SCAN_SWEEP_H

#include <stdbool.h>
#include <stdint.h>
#include "core/datatypes.h"
#include "core/freq_step.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * What to change if the radio misses stations or stops on nothing. Only the
 * first is known from the radio, and with strong signals only: fast copy and
 * the spectrum view read after it. The others are chosen, not measured.
 */

/** Coarse: from the retune to the reading, us. If weak stations are missed,
 * raise this first (each 500 us costs a quarter of the speed) */
#define SCAN_SWEEP_SETTLE_US 1500
/*
 * The strength comes up slowly after a retune (log of 2026-12-24): at 1.5 ms
 * nothing read -139 dBm and a radio next to this one -100; staying there,
 * -115 and +5. So a coarse reading is held against the others, not against
 * the squelch, and a closer look stays until it has come up.
 */
/** Fine: before the first reading, us, and how long it may take to come up,
 * ms: weak stations missed, raise it */
#define SCAN_SWEEP_FINE_US 2000
#define SCAN_SWEEP_RISE_MS 8
/** Coarse: something is there this far above the noise around, dB. Lower
 * finds weaker stations, with more closer looks at noise */
#define SCAN_SWEEP_FLOOR_DB 6
/** Once it has come up, through the wide filter: no more than this below the
 * squelch, dB */
#define SCAN_SWEEP_THERE_DB 5
/** Before the noise is known: this far below the squelch, dB */
#define SCAN_SWEEP_COARSE_DB 20
/** Fine: a station is this far above that noise, dB (heard through the wide
 * filter, about 3 dB more than through the narrow one) */
#define SCAN_SWEEP_NEED_DB 2
/** A neighbour 12.5 kHz off this much stronger: it is what is heard, dB */
#define SCAN_SWEEP_LEAK_DB 20
/** Readings this close are the same strength, dB */
#define SCAN_SWEEP_SAME_DB 3
/** All the neighbours within this of it, dB: wider than a channel ... */
#define SCAN_SWEEP_FLAT_DB 6
/** ... unless it is this strong, dBm: a radio next to this one, which the
 * receiver may hear on all of them */
#define SCAN_SWEEP_FLAT_MAX (-50)

/** The steps read at once span this much, Hz: the outermost are half of it
 * off, inside the +-9 kHz filter with room for the voice */
#define SCAN_SWEEP_SPAN_HZ 12500u
/** Steps this close are the same station heard twice, Hz */
#define SCAN_SWEEP_SAME_HZ 8000u
/** Going on from a station, what is heard this close is still it, Hz */
#define SCAN_SWEEP_LEFT_HZ 6250u
/** ... until the sweep is this far from it, Hz */
#define SCAN_SWEEP_AWAY_HZ 50000u
/** Neighbours read either side, this far and twice, Hz */
#define SCAN_SWEEP_GUARD_HZ 12500u
/** Steps read in a fine look, at most (1 kHz steps) */
#define SCAN_SWEEP_FINE_MAX 48

/** Left out of a scan of all frequencies: broadcast FM (Menu > FM radio) */
#define SCAN_SWEEP_BCAST_LO 87500000u
#define SCAN_SWEEP_BCAST_HI 108000000u

/** About what a coarse reading takes on the C62, us: three registers written
 * and one read (0.115 ms each at the bus's 200 kHz), the settling, and half
 * of the 100 us its sleep is rounded to */
#define SCAN_SWEEP_COST_US (SCAN_SWEEP_SETTLE_US + 510u)

/*
 * DMR comes in bursts of 27.5 ms every 60 ms. Waiting out the gap on one
 * reading after another took 38 ms each: instead as many as fit in a burst
 * are read in turn, over and over, for longer than the gap. Each is then
 * read about three times, one of them in a burst.
 */
/** Readings in turn: this many, 2 ms each, within a burst */
#define SCAN_SWEEP_TDMA_GROUP 11
/** ... for this long, ms */
#define SCAN_SWEEP_TDMA_MS 58

/** Signals with no call on them, passed over for a while: at most */
#ifndef SCAN_SWEEP_SKIPS
#define SCAN_SWEEP_SKIPS 24
#endif

/** What to sweep */
struct scanSweep {
    uint32_t lo, hi;         /**< Range, Hz */
    uint32_t step;           /**< Of freq_steps[], Hz */
    uint32_t start;          /**< Look here first; the steps go through it */
    uint32_t left;           /**< The station the scan goes on from, 0 none */
    uint32_t holeLo, holeHi; /**< Passed over; 0, 0: nothing */
    rssi_t open;             /**< A signal is one above this, dBm */
    int8_t dir;              /**< +1 up, -1 down */
    bool tdma;               /**< Sent in bursts (DMR) */
    uint8_t nSkip;
    uint32_t skip[SCAN_SWEEP_SKIPS]; /**< Not stopped on, Hz */
};

/* ---- The range typed ---- */

enum scanRangeError {
    SCAN_RANGE_OK = 0,
    SCAN_RANGE_LIMITS,   /**< An end the receiver cannot tune */
    SCAN_RANGE_BACKWARD, /**< To is below From */
    SCAN_RANGE_NARROW,   /**< Not even one step wide */
};

/**
 * Can this range be scanned?
 *
 * @param min, max: what the receiver tunes, Hz.
 */
static inline enum scanRangeError scanRange_check(uint32_t lo, uint32_t hi,
                                                  uint32_t step, uint32_t min,
                                                  uint32_t max)
{
    if (lo < min || lo > max || hi < min || hi > max)
        return SCAN_RANGE_LIMITS;
    if (hi < lo)
        return SCAN_RANGE_BACKWARD;
    if (hi - lo < step)
        return SCAN_RANGE_NARROW;
    return SCAN_RANGE_OK;
}

/**
 * A frequency typed, MHz with three digits before the point ("4460062" is
 * 446.0062 MHz, "446" 446 MHz).
 *
 * @return Hz, 0 for nothing or zeros.
 */
static inline uint32_t scanRange_typed(const char *digits)
{
    uint32_t hz = 0;
    for (uint32_t place = 100000000u; place != 0; place /= 10u) {
        if (*digits < '0' || *digits > '9')
            break;
        hz += (uint32_t)(*digits++ - '0') * place;
    }
    return hz;
}

/* ---- The steps of a range ---- */

struct scanRaster {
    uint32_t step;
    uint32_t base; /**< The first step, Hz; 8.33 kHz: its line number */
    int32_t n;     /**< How many */
};

/** Step i, Hz; also just outside the range */
static inline uint32_t scanRaster_hz(const struct scanRaster *r, int32_t i)
{
    if (r->step == FREQ_STEP_8K33)
        return freqStep_line833((uint32_t)((int32_t)r->base + i));
    return (uint32_t)((int64_t)r->base + (int64_t)i * r->step);
}

/**
 * The steps from lo to hi, going through `through` if it is in there, else
 * from lo on.
 */
static inline void scanRaster_init(struct scanRaster *r, uint32_t lo,
                                   uint32_t hi, uint32_t step,
                                   uint32_t through)
{
    r->step = step;
    if (step == FREQ_STEP_8K33) {
        uint32_t a = (uint32_t)((uint64_t)lo * 3u / 25000u);
        while (freqStep_line833(a) < lo)
            a++;
        uint32_t b = (uint32_t)((uint64_t)hi * 3u / 25000u) + 1u;
        while (b > a && freqStep_line833(b) > hi)
            b--;
        r->base = a;
        r->n = (int32_t)(b - a) + 1;
        return;
    }
    r->base = lo;
    if (through >= lo && through <= hi)
        r->base += (through - lo) % step;
    r->n = (int32_t)((hi - r->base) / step) + 1;
}

/** The step nearest to hz, within the range */
static inline int32_t scanRaster_index(const struct scanRaster *r, uint32_t hz)
{
    uint32_t first = scanRaster_hz(r, 0);
    if (hz <= first)
        return 0;
    int32_t i;
    if (r->step == FREQ_STEP_8K33)
        i = (int32_t)(((uint64_t)hz * 3u + 12500u) / 25000u - r->base);
    else
        i = (int32_t)((hz - first + r->step / 2u) / r->step);
    return (i < r->n) ? i : r->n - 1;
}

/** Steps one coarse reading covers */
static inline int32_t scanSweep_cell(uint32_t step)
{
    return (int32_t)(SCAN_SWEEP_SPAN_HZ / step) + 1;
}

/** About what one pass of a range with nothing in it takes, ms */
static inline uint32_t scanSweep_passMs(uint32_t lo, uint32_t hi,
                                        uint32_t step, bool tdma)
{
    if (hi < lo || step == 0)
        return 0;
    uint64_t steps = (hi - lo) / step + 1u;
    uint32_t cell = (uint32_t)scanSweep_cell(step);
    uint32_t cost = tdma ? SCAN_SWEEP_TDMA_MS * 1000u / SCAN_SWEEP_TDMA_GROUP
                         : SCAN_SWEEP_COST_US;
    return (uint32_t)((steps + cell - 1u) / cell * cost / 1000u);
}

/* ---- The noise around ---- */

/** The noise level the coarse readings show; all zero before the first */
struct scanFloor {
    int32_t level; /**< 1/16 dBm */
    uint8_t n;     /**< Readings so far, up to SCAN_FLOOR_READS */
};

/** Not used before this many readings */
#define SCAN_FLOOR_READS 16

/** Above this a coarse reading is something, dBm */
static inline rssi_t scanFloor_least(const struct scanFloor *f, rssi_t open)
{
    if (f->n < SCAN_FLOOR_READS)
        return open - SCAN_SWEEP_COARSE_DB;
    return (rssi_t)(f->level / 16) + SCAN_SWEEP_FLOOR_DB;
}

/**
 * A coarse reading. A station raises the level by a quarter dB at most, a
 * lower reading brings it down fast.
 */
static inline void scanFloor_add(struct scanFloor *f, rssi_t rssi)
{
    int32_t d = (int32_t)rssi * 16 - f->level;
    if (f->n == 0)
        f->level = (int32_t)rssi * 16;
    else if (d < 0)
        f->level += d / 4;
    else
        f->level += (d > 4) ? 4 : d;
    if (f->n < SCAN_FLOOR_READS)
        f->n++;
}

/** open, or higher where the noise plus `over` is above it, dBm */
static inline rssi_t scanFloor_over(const struct scanFloor *f, rssi_t open,
                                    rssi_t over)
{
    if (f->n < SCAN_FLOOR_READS)
        return open;
    rssi_t least = (rssi_t)(f->level / 16) + over;
    return (least > open) ? least : open;
}

/* ---- Which step it is ---- */

/**
 * Steps v[0..n-1] were read around step s: the one the station heard on s is
 * on. Up to the strongest one from there, then the middle of those about
 * as strong next to it (steps finer than the filter), as many as one
 * station is heard on.
 */
static inline int32_t scanSweep_centre(const rssi_t *v, int32_t n, int32_t s,
                                       uint32_t step)
{
    int32_t reach = (int32_t)(SCAN_SWEEP_SAME_HZ / step);
    int32_t top = s;
    /* From the foot of a strong one in more than one go */
    for (int32_t from = -1; from != top;) {
        from = top;
        for (int32_t k = from - reach; k <= from + reach; k++)
            if (k >= 0 && k < n && v[k] > v[top])
                top = k;
    }
    int32_t a = top, b = top;
    while (a > 0 && top - a < 2 * reach
           && v[a - 1] >= v[top] - SCAN_SWEEP_SAME_DB)
        a--;
    while (b < n - 1 && b - a < 2 * reach
           && v[b + 1] >= v[top] - SCAN_SWEEP_SAME_DB)
        b++;
    int32_t mid = (a + b) / 2;
    /* Between two of them: the stronger */
    if (((a + b) & 1) != 0 && v[mid + 1] > v[mid])
        mid++;
    return mid;
}

/**
 * A radio next to this one overloads the receiver and is heard on the
 * channels beside its own too, now and then only 3 dB weaker (log of
 * 2026-12-25: -21 dBm on 462.5625 and -24 on 462.575). Its own channel is the
 * one with the most on both sides of it.
 *
 * @param v, g: as in scanSweep_guard().
 * @return -1 or 1: it is on the channel SCAN_SWEEP_GUARD_HZ below or above,
 * 0 on this one, or too weak for that.
 */
static inline int scanSweep_beside(rssi_t v, const rssi_t g[4])
{
    int here = 2 * v + g[0] + g[2];
    int below = 2 * g[0] + g[1] + v;
    int above = 2 * g[2] + g[3] + v;
    if (g[0] >= SCAN_SWEEP_FLAT_MAX && below > here && below >= above)
        return -1;
    if (g[2] >= SCAN_SWEEP_FLAT_MAX && above > here)
        return 1;
    return 0;
}

/** What the neighbours of a frequency say of the signal on it */
enum scanGuard {
    SCAN_GUARD_STATION, /**< It is there */
    SCAN_GUARD_LEAK,    /**< It is a stronger one next to it */
    SCAN_GUARD_BROAD,   /**< It is wider than a channel */
};

/**
 * @param v: the strength on the frequency, dBm.
 * @param g: SCAN_SWEEP_GUARD_HZ and twice that below it, then above it.
 */
static inline enum scanGuard scanSweep_guard(rssi_t v, const rssi_t g[4])
{
    bool flat = v < SCAN_SWEEP_FLAT_MAX;
    bool edge = false;
    for (int side = 0; side < 4; side += 2) {
        rssi_t near = g[side], far = g[side + 1];
        if (near > v + SCAN_SWEEP_LEAK_DB)
            return SCAN_GUARD_LEAK;
        /* Rising, and no weaker after that: the foot of a strong one further
         * off, or the edge of something wide. With a dip in between, a
         * station of its own */
        if (near > v + SCAN_SWEEP_SAME_DB && far >= near - SCAN_SWEEP_SAME_DB)
            return SCAN_GUARD_LEAK;
        /* Level, then rising: the same, still further off. Taken for
         * something wide, the noise would be put above the strong one */
        if (near >= v - SCAN_SWEEP_SAME_DB && far > v + SCAN_SWEEP_FLAT_DB)
            return SCAN_GUARD_LEAK;
        if (near < v - SCAN_SWEEP_FLAT_DB || far < v - SCAN_SWEEP_FLAT_DB)
            flat = false;
        /* As strong for two channels one way: where something wide begins */
        if (near >= v - SCAN_SWEEP_SAME_DB && far >= v - SCAN_SWEEP_SAME_DB)
            edge = v < SCAN_SWEEP_FLAT_MAX;
    }
    return (flat || edge) ? SCAN_GUARD_BROAD : SCAN_GUARD_STATION;
}

#ifdef __cplusplus
}
#endif

#endif /* SCAN_SWEEP_H */
