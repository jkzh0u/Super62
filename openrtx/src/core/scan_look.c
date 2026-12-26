/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "hwconfig.h"
#include "core/scan_look.h"
#include "interfaces/delays.h"
#include "interfaces/radio.h"

#ifdef CONFIG_TETRA_LOG
#include "protocols/TETRA/TetraLog.h"
#define SCANLOG(...) tetraLog_printf(getTick(), __VA_ARGS__)
#else
#define SCANLOG(...) \
    do {             \
    } while (0)
#endif

#ifdef CONFIG_SCAN_LOOK

/** One call of scanLook_run() looks for about this long, ms */
#define CALL_MS 40
/** A finished batch nobody asked about for this long: the UI is gone, ms */
#define ABANDONED_MS 1000

/*
 * No lock: the UI writes a batch into the buffer not in use, then counts
 * `batch` up, and the result carries the number of the batch it is of.
 */
static struct scanLookItem list[2][SCAN_LOOK_MAX];
static volatile uint8_t listN[2];
static struct scanSweep sweeps[2];
static volatile bool isSweep[2];
static volatile uint32_t batch;
static volatile bool wanted;
static volatile int16_t doneHit;
static volatile uint32_t doneBatch;
static volatile uint32_t sweepHit, sweepAt;
static volatile rssi_t sweepLevel;

/* The rtx thread's */
static volatile bool running;
static uint32_t current; /* Batch being looked at */
static uint8_t pos;      /* Next channel of it */
static long long doneAt;
static struct scanRaster raster; /* The sweep's steps */
static int32_t step;             /* The next one to look at */
static uint32_t left;            /* The station it goes on from, 0 none */
static struct scanFloor noise;
static rssi_t coarseNow; /* What the look going on is for */
static long long roundAt; /* When this round of the range began */

void scanLook_start(const struct scanLookItem *items, uint8_t n)
{
    uint32_t next = batch + 1;
    if (n > SCAN_LOOK_MAX)
        n = SCAN_LOOK_MAX;
    memcpy(list[next & 1], items, n * sizeof(*items));
    listN[next & 1] = n;
    isSweep[next & 1] = false;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    batch = next;
    wanted = true;
}

void scanLook_startSweep(const struct scanSweep *s)
{
    uint32_t next = batch + 1;
    sweeps[next & 1] = *s;
    isSweep[next & 1] = true;
    sweepAt = s->start;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    batch = next;
    wanted = true;
}

uint32_t scanLook_sweepHit(void)
{
    return sweepHit;
}

rssi_t scanLook_sweepLevel(void)
{
    return sweepLevel;
}

uint32_t scanLook_sweepAt(void)
{
    return sweepAt;
}

void scanLook_stop(void)
{
    wanted = false;
}

bool scanLook_result(int *hit)
{
    if (doneBatch != batch)
        return false;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    *hit = doneHit;
    return true;
}

bool scanLook_active(void)
{
    return wanted || running;
}

bool scanLook_keeps(void)
{
    return wanted && running;
}

void scanLook_retuned(void)
{
    if (running) {
        radio_scanLookDrop();
        radio_sweepPriority(false);
    }
    running = false;
}

static void finish(int hit)
{
    doneHit = (int16_t)hit;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    doneBatch = current;
    doneAt = getTick();
}

/** @return true if a signal is on it. */
static bool look(const struct scanLookItem *it)
{
    struct scanLookReads reads = { 0 };
    enum scanLookVerdict v;

    radio_scanLookTune(it->hz, it->wide);
    delayUs(SCAN_LOOK_SETTLE_US);
    long long t0 = getTick();
    while ((v = scanLook_judge(&reads, radio_getRssi(),
                               (uint32_t)(getTick() - t0), it->open, it->tdma))
           == SCAN_LOOK_MORE) {
        if (!wanted || batch != current)
            return false;
        delayUs(SCAN_LOOK_READ_US);
    }
    return v == SCAN_LOOK_BUSY;
}

static rssi_t sweepRead(uint32_t hz, bool coarse, bool tdma);

/** Not wanted any more, or something else is */
static bool dropped(void)
{
    return !wanted || batch != current;
}

/**
 * Stay on the frequency tuned until the strength has come up.
 *
 * @param rssi: the first reading, dBm.
 * @param tdma: sent in bursts: for longer than the gap between them.
 * @return bursts: the strongest reading; else as it is once up, not the
 * noise's peak.
 */
static rssi_t sweepStay(rssi_t rssi, bool tdma)
{
    int ms = tdma ? SCAN_LOOK_TDMA_MS + SCAN_SWEEP_RISE_MS
                  : SCAN_SWEEP_RISE_MS;
    long long t0 = getTick();
    rssi_t before = rssi, last = rssi;
    while (!dropped() && getTick() - t0 < ms) {
        delayUs(SCAN_LOOK_READ_US);
        before = last;
        last = radio_getRssi();
        if (last > rssi)
            rssi = last;
    }
    return tdma ? rssi : (rssi_t)((before + last) / 2);
}

/** After a coarse reading with something in it: is there, once it has come
 * up? Before the closer look, which takes longer the finer the steps */
static bool sweepThere(const struct scanSweep *s, uint32_t mid, rssi_t rssi)
{
    if (s->tdma)
        rssi = sweepRead(mid, true, false);
    return sweepStay(rssi, s->tdma) > s->open - SCAN_SWEEP_THERE_DB;
}

/**
 * The strength on a frequency, dBm.
 *
 * @param coarse: through the widest filter, read once, right away; else the
 * narrow one, staying until it has come up.
 * @param tdma: sent in bursts: for longer than the gap between them.
 */
static rssi_t sweepRead(uint32_t hz, bool coarse, bool tdma)
{
    radio_scanSweepTune(hz, coarse);
    delayUs(coarse ? SCAN_SWEEP_SETTLE_US : SCAN_SWEEP_FINE_US);
    rssi_t rssi = radio_getRssi();
    return coarse ? rssi : sweepStay(rssi, tdma);
}

/**
 * The strongest reading on each of these, sent in bursts: read in turn for
 * longer than the gap between two (SCAN_SWEEP_TDMA_GROUP).
 */
static void sweepReadBursts(const uint32_t *hz, rssi_t *v, int32_t n)
{
    for (int32_t k = 0; k < n; k++)
        v[k] = -200;
    long long t0 = getTick();
    do {
        for (int32_t k = 0; k < n; k++) {
            rssi_t r = sweepRead(hz[k], true, false);
            if (r > v[k])
                v[k] = r;
        }
    } while (!dropped() && getTick() - t0 < SCAN_SWEEP_TDMA_MS);
}

/** What is heard on hz, this strong, with the neighbours as in
 * scanSweep_guard() */
static bool sweepGuard(rssi_t top, const rssi_t around[4])
{
    enum scanGuard g = scanSweep_guard(top, around);
    /* On television's band the noise is that high: no closer looks at the
     * rest of it */
    if (g == SCAN_GUARD_BROAD && noise.level < coarseNow * 16)
        noise.level = coarseNow * 16;
    return g == SCAN_GUARD_STATION;
}

/** Received lately, with no call on it? */
static bool skipped(const struct scanSweep *s, uint32_t hz)
{
    for (uint8_t k = 0; k < s->nSkip; k++) {
        uint32_t p = s->skip[k];
        if (((hz > p) ? hz - p : p - hz) < SCAN_SWEEP_LEFT_HZ)
            return true;
    }
    return false;
}

/** The station the sweep goes on from, or one passed over? */
static bool known(const struct scanSweep *s, uint32_t hz)
{
    uint32_t off = (hz > left) ? hz - left : left - hz;
    return (left != 0 && off < SCAN_SWEEP_LEFT_HZ) || skipped(s, hz);
}

/** Steps of half a channel: hz or the one next to it, whichever has the most
 * on both sides */
static uint32_t sweepHalf(const struct scanSweep *s, uint32_t hz)
{
    rssi_t v[5];
    int best = 0, most = INT32_MIN;

    for (int k = 0; k < 5 && !dropped(); k++)
        v[k] = sweepRead(hz + (uint32_t)(k - 2) * s->step, false, s->tdma);
    if (dropped())
        return hz;
    for (int k = 1; k < 4; k++) {
        int sum = 2 * v[k] + v[k - 1] + v[k + 1];
        if (sum > most) {
            most = sum;
            best = k - 2;
        }
    }
    return hz + (uint32_t)best * s->step;
}

/**
 * Is a station on hz, and not leaking there from another frequency?
 *
 * @return its frequency, 0 for none: the channel beside hz if a radio next to
 * this one is on that.
 */
static uint32_t sweepStation(const struct scanSweep *s, uint32_t hz,
                             rssi_t open)
{
    /* Two channels to go at most: further off it is not heard that well */
    for (int tries = 0; tries < 3; tries++) {
        rssi_t around[4];
        rssi_t top = sweepRead(hz, false, s->tdma);
        if (dropped() || top <= open)
            return 0;

        for (int k = 0; k < 4; k++) {
            uint32_t off = SCAN_SWEEP_GUARD_HZ * (uint32_t)((k & 1) + 1);
            around[k] = sweepRead((k < 2) ? hz - off : hz + off, false,
                                  s->tdma);
            if (dropped())
                return 0;
        }
        SCANLOG("scan: %lu Hz %d dBm, below %d %d, above %d %d",
                (unsigned long)hz, (int)top, (int)around[0], (int)around[1],
                (int)around[2], (int)around[3]);

        bool half = s->step == SCAN_SWEEP_GUARD_HZ / 2u;
        int side = (half || s->step == SCAN_SWEEP_GUARD_HZ)
                 ? scanSweep_beside(top, around) : 0;
        if (side == 0) {
            sweepLevel = top;
            return sweepGuard(top, around) ? hz : 0;
        }
        hz = (side < 0) ? hz - SCAN_SWEEP_GUARD_HZ : hz + SCAN_SWEEP_GUARD_HZ;
        if (half)
            hz = sweepHalf(s, hz);
        if (hz < s->lo || hz > s->hi || known(s, hz))
            return 0;
    }
    return 0;
}

/**
 * The closer look at the steps lo to lo + m - 1.
 *
 * @return true with sweepHit set if one has a station.
 */
static bool sweepFine(const struct scanSweep *s, int32_t lo, int32_t m)
{
    rssi_t v[SCAN_SWEEP_FINE_MAX];
    /* A station on the last of them is heard this far past it */
    int32_t reach = 2 * (int32_t)(SCAN_SWEEP_SAME_HZ / raster.step);
    int32_t n = m + 2 * reach;
    rssi_t open = scanFloor_over(&noise, s->open, SCAN_SWEEP_NEED_DB);

    if (n > SCAN_SWEEP_FINE_MAX)
        n = SCAN_SWEEP_FINE_MAX;
    for (int32_t k = 0; k < n; k++) {
        v[k] = sweepRead(scanRaster_hz(&raster, lo - reach + k), false,
                         s->tdma);
        if (dropped())
            return false;
    }

    int32_t looked = -1;
    for (int32_t j = 0; j < m; j++) {
        int32_t k = reach + ((s->dir > 0) ? j : m - 1 - j);
        if (k >= n || v[k] <= open - 2)
            continue;
        int32_t c = scanSweep_centre(v, n, k, raster.step);
        if (c == looked)
            continue;
        looked = c;
        int32_t i = lo - reach + c;
        /* Ahead of these steps: the next look has it in its middle */
        if ((s->dir > 0) ? (i >= lo + m) : (i < lo))
            continue;
        if (i < 0 || i >= raster.n)
            continue;
        uint32_t hz = scanRaster_hz(&raster, i);
        if (known(s, hz))
            continue;
        hz = sweepStation(s, hz, open);
        if (hz != 0) {
            sweepHit = hz;
            SCANLOG("scan: stops on %lu Hz, %d dBm", (unsigned long)hz,
                    (int)sweepLevel);
            return true;
        }
        if (dropped())
            return false;
    }
    return false;
}

/** On to the next steps, m further; around at the end */
static void sweepOn(const struct scanSweep *s, int32_t m)
{
    step += (s->dir > 0) ? m : -m;
    if (step >= 0 && step < raster.n) {
        uint32_t hz = scanRaster_hz(&raster, step);
        if (hz >= s->holeLo && hz < s->holeHi)
            step = scanRaster_index(&raster,
                                    (s->dir > 0) ? s->holeHi : s->holeLo - 1u);
        uint32_t off = (hz > left) ? hz - left : left - hz;
        if (off > SCAN_SWEEP_AWAY_HZ)
            left = 0;
    } else {
        step = (s->dir > 0) ? 0 : raster.n - 1;
        left = 0;
        SCANLOG("scan: at the end after %ld ms, noise %d dBm",
                (long)(getTick() - roundAt), (int)(noise.level / 16));
        roundAt = getTick();
    }
}

/** The steps one coarse reading covers, from `step` on */
static int32_t sweepCell(const struct scanSweep *s, int32_t *lo, uint32_t *mid)
{
    int32_t m = scanSweep_cell(raster.step);
    int32_t room = (s->dir > 0) ? raster.n - step : step + 1;
    if (m > room)
        m = room;
    *lo = (s->dir > 0) ? step : step - m + 1;
    uint32_t a = scanRaster_hz(&raster, *lo);
    uint32_t b = scanRaster_hz(&raster, *lo + m - 1);
    *mid = a + (b - a) / 2u;
    return m;
}

/** The next steps of several readings, for signals sent in bursts */
static bool sweepLookBursts(const struct scanSweep *s)
{
    int32_t from[SCAN_SWEEP_TDMA_GROUP], lo[SCAN_SWEEP_TDMA_GROUP];
    int32_t m[SCAN_SWEEP_TDMA_GROUP];
    uint32_t mid[SCAN_SWEEP_TDMA_GROUP], leftAt[SCAN_SWEEP_TDMA_GROUP];
    rssi_t v[SCAN_SWEEP_TDMA_GROUP];
    int32_t n = 0;

    sweepAt = scanRaster_hz(&raster, step);
    do {
        from[n] = step;
        leftAt[n] = left;
        m[n] = sweepCell(s, &lo[n], &mid[n]);
        sweepOn(s, m[n]);
        n++;
        /* Not past the end of the range and round again */
    } while (n < SCAN_SWEEP_TDMA_GROUP
             && ((s->dir > 0) ? step > from[n - 1] : step < from[n - 1]));
    int32_t next = step;
    uint32_t nextLeft = left;

    sweepReadBursts(mid, v, n);
    if (!dropped())
        for (int32_t k = 0; k < n; k++)
            scanFloor_add(&noise, v[k]);
    /* The strongest first: a radio close by is heard on the steps around */
    while (!dropped()) {
        int32_t k = 0;
        for (int32_t c = 1; c < n; c++)
            if (v[c] > v[k])
                k = c;
        if (v[k] <= scanFloor_least(&noise, s->open))
            break;
        coarseNow = v[k];
        step = from[k];
        left = leftAt[k];
        if (sweepThere(s, mid[k], v[k]) && sweepFine(s, lo[k], m[k]))
            return true;
        v[k] = -200;
    }
    step = next;
    left = nextLeft;
    return false;
}

/** The next steps. @return true if a station is on one. */
static bool sweepLook(const struct scanSweep *s)
{
    if (s->tdma)
        return sweepLookBursts(s);

    int32_t lo;
    uint32_t mid;
    int32_t m = sweepCell(s, &lo, &mid);

    sweepAt = scanRaster_hz(&raster, step);
    rssi_t least = scanFloor_least(&noise, s->open);
    rssi_t rssi = sweepRead(mid, true, false);
    if (dropped())
        return false;
    scanFloor_add(&noise, rssi);
    bool hit = false;
    if (rssi > least) {
        coarseNow = rssi;
        if (sweepThere(s, mid, rssi))
            hit = sweepFine(s, lo, m);
    }
    if (!hit && !dropped())
        sweepOn(s, m);
    return hit;
}

static void sweepBegin(const struct scanSweep *s)
{
    scanRaster_init(&raster, s->lo, s->hi, s->step, s->start);
    step = scanRaster_index(&raster, s->start);
    left = s->left;
    noise.level = 0;
    noise.n = 0;
    roundAt = getTick();
    SCANLOG("scan: %lu to %lu Hz %s from %lu, steps of %lu, %u passed over",
            (unsigned long)s->lo, (unsigned long)s->hi,
            (s->dir > 0) ? "up" : "down", (unsigned long)s->start,
            (unsigned long)s->step, (unsigned)s->nSkip);
}

bool scanLook_run(void)
{
    if (!wanted) {
        if (running) {
            running = false;
            radio_scanLookStop();
            radio_sweepPriority(false);
        }
        return false;
    }
    if (!running) {
        running = true;
        radio_sweepPriority(true);
        radio_scanLookStart();
    }

    long long t0 = getTick();
    do {
        if (current != batch) {
            current = batch;
            pos = 0;
            if (isSweep[current & 1])
                sweepBegin(&sweeps[current & 1]);
        }
        if (doneBatch == current) {
            /* Waiting for the UI's next batch */
            if (getTick() - doneAt > ABANDONED_MS)
                wanted = false;
            else
                sleepFor(0u, 2u);
            return true;
        }
        if (isSweep[current & 1]) {
            if (sweepLook(&sweeps[current & 1]))
                finish(0);
        } else if (pos >= listN[current & 1]) {
            finish(-1);
        } else if (look(&list[current & 1][pos])) {
            if (batch == current)
                finish(pos);
        } else {
            pos++;
        }
    } while (wanted && getTick() - t0 < CALL_MS);
    return true;
}

#endif /* CONFIG_SCAN_LOOK */
