/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Fast copy of a DMR radio: the sweep finds a bursting transmitter by its
 * signal strength, with a simulated receiver and the rtx thread's timing
 * (fast_copy.c): each read takes the retune, the settling and the SPI,
 * groups back to back up to FAST_COPY_SWEEP_CALL_MS a call, then the other
 * threads run before the next call.
 */

#include <cstdio>
#include <cstdlib>
#include <catch2/catch_test_macros.hpp>
#include "core/fast_copy.h"
#include "core/fast_copy_sweep.h"

static const uint32_t LO = 400000000, HI = 480000000;

/* A transmitter: on hz, this strong on its channel, bursting (DMR: 27.5 ms
 * every 60 ms) or continuous */
struct tx {
    uint32_t hz;
    rssi_t level;
    bool bursts;
};

/* The receiver: how a signal off the tuned frequency reads */
enum model {
    /*
     * Pessimistic: nothing heard past twice the filter's half width (the
     * model the sweep was first tested with), noise at -98
     */
    MODEL_STEEP,
    /*
     * A strong signal leaks into the channels next to it (adjacent channel
     * rejection about 50 dB with the wide filter, more with the narrow
     * one), noise at -120 with a few dB of jitter
     */
    MODEL_LEAKY,
};

struct sim {
    enum model m;
    long long phase;  /* Of the bursts, ms */
    tx radio[3];
    int nRadio;
    unsigned seed;
};

static rssi_t noise(sim &s)
{
    s.seed = s.seed * 1103515245u + 12345u;
    return (rssi_t)(-120 + (int)((s.seed >> 16) % 7) - 3);
}

static rssi_t heardOne(sim &s, const tx &r, uint32_t hz, bool wide,
                       long long tMs)
{
    if (r.bursts && ((tMs + s.phase) % 60) >= 27)
        return -200;
    uint32_t d = (hz > r.hz) ? hz - r.hz : r.hz - hz;
    if (s.m == MODEL_STEEP) {
        uint32_t half = wide ? 12500 : 6250;
        if (d < half)
            return (rssi_t)(r.level - (rssi_t)(d * 2 / half));
        if (d < 2 * half)
            return (rssi_t)(r.level - 30);
        return -200;
    }
    /* Leaky: flat to the filter's edge, then down to the rejection at a
     * channel off, then nothing past a channel and a half */
    uint32_t edge = wide ? 10000 : 5000;
    int reject = wide ? 50 : 60;
    if (d <= edge)
        return r.level;
    if (d <= 25000)
        return (rssi_t)(r.level - (int)((d - edge) * (uint32_t)reject
                                        / (25000 - edge)));
    if (d <= 37500)
        return (rssi_t)(r.level - reject - (int)((d - 25000) * 30 / 12500));
    return -200;
}

static rssi_t heard(sim &s, uint32_t hz, bool wide, long long tMs)
{
    rssi_t r = (s.m == MODEL_STEEP) ? -98 : noise(s);
    for (int i = 0; i < s.nRadio; i++) {
        rssi_t v = heardOne(s, s.radio[i], hz, wide, tMs);
        if (v > r)
            r = v;
    }
    return r;
}

struct run {
    bool found;
    uint32_t hz;
    long long ms;
    uint16_t passes;
};

/*
 * As on the radio (fast_copy.c): each read takes readUs; groups back to back
 * until FAST_COPY_SWEEP_CALL_MS is used up, then gapMs for the other threads
 */
static run sweepFor(sim &s, uint32_t start, long long limitMs,
                    long long readUs = 1700, long long gapMs = 100,
                    const uint32_t *known = nullptr, size_t nKnown = 0)
{
    static struct fcSweep sw;
    long long us = 0;
    fcSweep_init(&sw, start, LO, HI, 0);
    for (size_t i = 0; i < nKnown; i++)
        fcSweep_addKnown(&sw, known[i]);
    fcSweep_startList(&sw, 0);
    while (us / 1000 < limitMs) {
        long long c0 = us / 1000;
        for (;;) {
            fcSweep_beginCall(&sw, us / 1000);
            do {
                for (int k = 0; k < sw.n; k++) {
                    us += readUs;
                    fcSweep_read(&sw, k, heard(s, sw.hz[k], sw.wide,
                                               us / 1000));
                }
            } while (us / 1000 - sw.since < FCSWEEP_GROUP_MS);
            long long now = us / 1000;
            if (fcSweep_endCall(&sw, now))
                return { true, sw.found, now, sw.passes };
            if (now - c0 + FCSWEEP_GROUP_MS > FAST_COPY_SWEEP_CALL_MS)
                break;
        }
        us += gapMs * 1000;
    }
    return { false, 0, limitMs, sw.passes };
}

static sim one(enum model m, uint32_t hz, long long phase = 0,
               rssi_t level = -40)
{
    sim s;
    s.m = m;
    s.phase = phase;
    s.nRadio = (hz != 0) ? 1 : 0;
    s.radio[0] = { hz, level, true };
    s.seed = 1;
    return s;
}

TEST_CASE("Fast copy sweep order goes out both ways", "[fastcopy]")
{
    REQUIRE(fcSweep_offset(0) == 0);
    REQUIRE(fcSweep_offset(1) == 1);
    REQUIRE(fcSweep_offset(2) == -1);
    REQUIRE(fcSweep_offset(3) == 2);
    REQUIRE(fcSweep_offset(4) == -2);
}

TEST_CASE("Fast copy sweep finds a DMR radio", "[fastcopy]")
{
    const uint32_t radios[] = { 462562500, 446006250, 451000000, 470000000,
                                400012500, 462700000, 479987500 };
    for (enum model m : { MODEL_STEEP, MODEL_LEAKY }) {
        for (uint32_t radio : radios) {
            for (long long phase = 0; phase < 60; phase += 7) {
                sim s = one(m, radio, phase);
                run r = sweepFor(s, 446000000, 400000);
                sim s2 = one(m, radio, phase);
                run slow = sweepFor(s2, 446000000, 400000, 3000);
                INFO("model " << m << " radio " << radio << " phase "
                              << phase);
                REQUIRE(r.found);
                REQUIRE(fastCopy_channel(r.hz) == radio);
                /* Slower reads: smaller groups, each step still seen
                 * within a burst */
                REQUIRE(slow.found);
                REQUIRE(fastCopy_channel(slow.hz) == radio);
                REQUIRE(r.passes == 0);
            }
        }
    }
}

TEST_CASE("Fast copy sweep: a whole pass of the band", "[fastcopy]")
{
    /* Nothing found: one pass is 3200 steps of 25 kHz, every channel */
    sim s = one(MODEL_LEAKY, 0);
    run r = sweepFor(s, 446000000, 60000);
    REQUIRE_FALSE(r.found);
    /* About 20 s each */
    printf("fast copy: %u passes of the band in 60 s\n", r.passes);
    REQUIRE(r.passes >= 2);

    /* A radio at the far end of the band from where this one is tuned */
    s = one(MODEL_LEAKY, 479987500);
    r = sweepFor(s, 446000000, 120000);
    REQUIRE(r.found);
    REQUIRE(fastCopy_channel(r.hz) == 479987500);
    printf("fast copy: far end of the band (34 MHz away) in %lld ms\n", r.ms);
    REQUIRE(r.ms < 22000);
    /* The steep receiver: the second pass at the latest */
    s = one(MODEL_STEEP, 479987500);
    r = sweepFor(s, 446000000, 120000);
    REQUIRE(r.found);
    REQUIRE(fastCopy_channel(r.hz) == 479987500);
    printf("fast copy: the same, steep receiver, in %lld ms\n", r.ms);
    REQUIRE(r.ms < 35000);
}

TEST_CASE("Fast copy sweep near the start is quick", "[fastcopy]")
{
    /* 1 MHz away: 40 coarse steps, then a look */
    sim s = one(MODEL_LEAKY, 447000000);
    run r = sweepFor(s, 446000000, 60000);
    REQUIRE(r.found);
    REQUIRE(fastCopy_channel(r.hz) == 447000000);
    printf("fast copy: 1 MHz away in %lld ms\n", r.ms);
    REQUIRE(r.ms < 1500);
    /* The user's case: the C62 on 462.5625, the AnyTone on 462.700 */
    s = one(MODEL_LEAKY, 462700000, 13);
    r = sweepFor(s, 462562500, 60000);
    REQUIRE(r.found);
    REQUIRE(fastCopy_channel(r.hz) == 462700000);
    printf("fast copy: 137.5 kHz away in %lld ms\n", r.ms);
    REQUIRE(r.ms < 1000);
}

TEST_CASE("Fast copy sweep with nothing keeps looking", "[fastcopy]")
{
    sim s = one(MODEL_STEEP, 0);
    run r = sweepFor(s, 446000000, 300000);
    REQUIRE_FALSE(r.found);
    REQUIRE(r.passes >= 2);
}

TEST_CASE("Fast copy sweep: a slow rtx thread still finds the radio",
          "[fastcopy][sweep]")
{
    /* 300 ms between calls, slow reads */
    for (long long phase = 0; phase < 60; phase += 7) {
        sim s = one(MODEL_STEEP, 462700000, phase);
        run r = sweepFor(s, 462000000, 120000, 2500, 300);
        INFO("phase " << phase);
        REQUIRE(r.found);
        REQUIRE(r.hz >= 462697500);
        REQUIRE(r.hz <= 462702500);
    }
}

TEST_CASE("Fast copy sweep passes a base station by for the radio",
          "[fastcopy][sweep]")
{
    /* A TETRA base station between, on all the time at -65 dBm, and a
     * weaker (-60) one past the radio: the radio, -40, is taken */
    for (enum model m : { MODEL_STEEP, MODEL_LEAKY }) {
        sim s = one(m, 452137500, 5);
        s.radio[1] = { 449012500, -65, false };
        s.radio[2] = { 453500000, -60, false };
        s.nRadio = 3;
        run r = sweepFor(s, 446000000, 120000);
        INFO("model " << m);
        REQUIRE(r.found);
        REQUIRE(fastCopy_channel(r.hz) == 452137500);
    }
    /* Only the base stations: the stronger one, at the end of the pass */
    sim s = one(MODEL_LEAKY, 0);
    s.radio[0] = { 449012500, -65, false };
    s.radio[1] = { 453500000, -62, false };
    s.nRadio = 2;
    run r = sweepFor(s, 446000000, 120000);
    REQUIRE(r.found);
    REQUIRE(fastCopy_channel(r.hz) == 453500000);
}

TEST_CASE("Fast copy sweep follows a signal past the fine span",
          "[fastcopy][sweep]")
{
    /* A coarse hit off to one side: the fine sweep moves to the middle */
    struct fcSweep s;
    fcSweep_init(&s, 446000000, LO, HI, 0);
    fcSweep_startFineAt(&s, 446000000, FCSWEEP_FROM_FINAL, 0);
    sim m = one(MODEL_LEAKY, 446031250);
    m.radio[0].bursts = false;
    long long t = 0;
    while (s.phase == FCSWEEP_FINE) {
        for (int k = 0; k < s.n; k++)
            fcSweep_read(&s, k, heard(m, s.hz[k], s.wide, t));
        t += FCSWEEP_GROUP_MS;
        fcSweep_endCall(&s, t);
    }
    REQUIRE(s.phase == FCSWEEP_DONE);
    REQUIRE(s.found == 446031250);
    /* A flat top, a receiver overloaded across the whole span: not
     * followed */
    fcSweep_startFineAt(&s, 446000000, FCSWEEP_FROM_FINAL, 0);
    while (s.phase == FCSWEEP_FINE) {
        for (int k = 0; k < s.n; k++)
            fcSweep_read(&s, k, -30);
        t += FCSWEEP_GROUP_MS;
        fcSweep_endCall(&s, t);
    }
    REQUIRE(s.found == 446000000);
}

TEST_CASE("Fast copy sweep group size follows the read time",
          "[fastcopy][sweep]")
{
    /* Each step read at least three times in a group, less than a burst
     * apart, whatever a read takes */
    for (long long readUs : { 800, 1700, 2500, 4000 }) {
        struct fcSweep s;
        fcSweep_init(&s, 446000000, LO, HI, 0);
        long long us = 0;
        for (int g = 0; g < 4; g++) {
            unsigned rounds = 0;
            long long r0 = us;
            do {
                for (int k = 0; k < s.n; k++) {
                    us += readUs;
                    fcSweep_read(&s, k, -120);
                }
                rounds++;
            } while (us / 1000 - s.since < FCSWEEP_GROUP_MS);
            long long roundUs = (us - r0) / rounds;
            INFO("read " << readUs << " us, group " << (int)s.n);
            if (g > 0) {
                REQUIRE(roundUs <= 27000);
                REQUIRE(rounds >= 3);
            }
            fcSweep_endCall(&s, us / 1000);
        }
    }
}

TEST_CASE("Fast copy sweep reads the known frequencies first",
          "[fastcopy][sweep]")
{
    /* The channel list's frequencies, one of them the radio's, far from
     * where this one is tuned: found in about a second, not the 30 MHz of
     * band in between */
    static uint32_t known[100];
    for (size_t i = 0; i < 100; i++)
        known[i] = 410000000 + (uint32_t)i * 112500;
    known[73] = 476012500;
    for (long long phase = 0; phase < 60; phase += 11) {
        sim s = one(MODEL_STEEP, 476012500, phase, -36);
        run r = sweepFor(s, 446000000, 60000, 1700, 100, known, 100);
        INFO("phase " << phase);
        REQUIRE(r.found);
        REQUIRE(fastCopy_channel(r.hz) == 476012500);
        REQUIRE(r.ms < 2200);
    }
    /* Not on any of them: the band as before */
    sim s = one(MODEL_STEEP, 447000000, 0, -36);
    run r = sweepFor(s, 446000000, 60000, 1700, 100, known, 100);
    REQUIRE(r.found);
    REQUIRE(fastCopy_channel(r.hz) == 447000000);
    /* Outside the band, twice: left out */
    struct fcSweep sw;
    fcSweep_init(&sw, 446000000, LO, HI, 0);
    fcSweep_addKnown(&sw, 146520000);
    fcSweep_addKnown(&sw, 462562500);
    fcSweep_addKnown(&sw, 462562500);
    REQUIRE(sw.nList == 1);
}

/* A search of lo to hi, or of these pieces, as fast_copy.c spanNext() */
static run sweepRange(sim &s, uint32_t start, const fcSpan *piece, int n,
                      long long limitMs, long long readUs = 2000,
                      long long gapMs = 20)
{
    static struct fcSweep sw;
    long long us = 0;
    int at = 0;
    uint16_t pass = 0;
    fcSweep_init(&sw, start, piece[0].lo, piece[0].hi, 0);
    while (us / 1000 < limitMs) {
        long long c0 = us / 1000;
        do {
            fcSweep_beginCall(&sw, us / 1000);
            do {
                for (int k = 0; k < sw.n; k++) {
                    if (sw.phase == FCSWEEP_COARSE) {
                        REQUIRE(sw.hz[k] >= piece[at].lo);
                        REQUIRE(sw.hz[k] <= piece[at].hi);
                    }
                    us += readUs;
                    fcSweep_read(&sw, k, heard(s, sw.hz[k], sw.wide,
                                               us / 1000));
                }
            } while (us / 1000 - sw.since < FCSWEEP_GROUP_MS);
            if (fcSweep_endCall(&sw, us / 1000))
                return { true, sw.found, us / 1000, pass };
            if (n > 1 && sw.passes != pass) {
                if (++at == n) {
                    at = 0;
                    pass++;
                }
                fcSweep_initPass(&sw, start, piece[at].lo, piece[at].hi, pass,
                                 us / 1000);
            }
        } while (us / 1000 - c0 + FCSWEEP_GROUP_MS <= FAST_COPY_SWEEP_CALL_MS);
        us += gapMs * 1000;
    }
    return { false, 0, limitMs, n > 1 ? pass : sw.passes };
}

TEST_CASE("Fast copy sweep of a range typed", "[fastcopy][sweep]")
{
    /* Found in it, and not the stronger one 100 kHz past its end, nor the
     * one just past it, which the closer look reaches */
    const fcSpan range = { 446000000, 446200000 };
    for (uint32_t other : { 446300000u, 446212500u }) {
        sim s = one(MODEL_LEAKY, 446093750, 3);
        s.radio[1] = { other, -30, true };
        s.nRadio = 2;
        INFO("other " << other);
        run r = sweepRange(s, 462562500, &range, 1, 60000);
        REQUIRE(r.found);
        REQUIRE(fastCopy_channel(r.hz) == 446093750);
    }
    sim s = one(MODEL_LEAKY, 0);
    for (uint32_t other : { 446225000u, 446212500u, 445987500u }) {
        INFO("only " << other);
        s = one(MODEL_LEAKY, other, 3);
        REQUIRE_FALSE(sweepRange(s, 462562500, &range, 1, 30000).found);
    }
    /* At its ends */
    for (uint32_t end : { range.lo, range.hi }) {
        s = one(MODEL_LEAKY, end, 3);
        run r = sweepRange(s, 462562500, &range, 1, 60000);
        REQUIRE(r.found);
        REQUIRE(fastCopy_channel(r.hz) == end);
    }
    /* As narrow as they come */
    const fcSpan narrow = { 446000000, 446012500 };
    s = one(MODEL_LEAKY, 446006250, 3);
    REQUIRE(sweepRange(s, 0, &narrow, 1, 10000).found);
    s = one(MODEL_LEAKY, 0);
    run none = sweepRange(s, 0, &narrow, 1, 10000);
    REQUIRE_FALSE(none.found);
    REQUIRE(none.passes > 10);
}

TEST_CASE("Fast copy sweep of all frequencies", "[fastcopy][sweep]")
{
    const fcSpan bands[2] = { { 137000000, 174000000 },
                              { 400000000, 480000000 } };
    fcSpan p[FCSWEEP_SPANS];
    int n = fcSpans_all(p, 446000000, 18000000, 600000000, bands);
    REQUIRE(n == 6);
    /* This band, the other one, the rest; each frequency once, less
     * broadcast FM */
    REQUIRE(p[0].lo == 400000000);
    REQUIRE(p[1].lo == 137000000);
    uint64_t sum = 0;
    for (int k = 0; k < n; k++) {
        REQUIRE(p[k].hi > p[k].lo);
        REQUIRE((p[k].hi <= FCSWEEP_BCAST_LO || p[k].lo >= FCSWEEP_BCAST_HI));
        sum += p[k].hi - p[k].lo;
    }
    REQUIRE(sum == 600000000 - 18000000
                       - (FCSWEEP_BCAST_HI - FCSWEEP_BCAST_LO));
    REQUIRE(fcSpans_all(p, 220000000, 18000000, 600000000, bands) == 6);
    REQUIRE(p[0].lo == 174000000);
    REQUIRE(p[0].hi == 400000000);
    /* On broadcast FM: from the radio's bands on */
    REQUIRE(fcSpans_all(p, 98000000, 18000000, 600000000, bands) == 6);
    REQUIRE(p[0].lo == 137000000);

    n = fcSpans_all(p, 446000000, 18000000, 600000000, bands);
    for (uint32_t radio : { 446006250u, 155000000u, 224000000u, 520000000u,
                            120000000u, 27205000u }) {
        sim s = one(MODEL_LEAKY, radio, 9);
        run r = sweepRange(s, 446000000, p, n, 240000);
        INFO("radio " << radio);
        REQUIRE(r.found);
        /* In steps of 6.25 kHz: DMR reception takes up the rest */
        REQUIRE(r.hz + 3125 >= radio);
        REQUIRE(r.hz <= radio + 3125);
        printf("fast copy: all frequencies, %lu kHz in %lld ms\n",
               (unsigned long)(radio / 1000), r.ms);
    }
    /* What the screen says one pass takes */
    sim s = one(MODEL_LEAKY, 0);
    long long said = fcSweep_passMs((uint32_t)sum);
    run r = sweepRange(s, 446000000, p, n, said * 5 / 4);
    REQUIRE_FALSE(r.found);
    REQUIRE(r.passes == 1);
}

TEST_CASE("Fast copy sweep: television is not the radio", "[fastcopy][sweep]")
{
    /* 6 MHz as strong all over, a radio past it */
    struct fcSweep sw;
    fcSweep_init(&sw, 470000000, 470000000, 490000000, 0);
    long long us = 0;
    bool found = false;
    while (!found && us < 60000000) {
        fcSweep_beginCall(&sw, us / 1000);
        do {
            for (int k = 0; k < sw.n; k++) {
                us += 2000;
                uint32_t hz = sw.hz[k];
                bool tv = hz >= 476000000 && hz <= 482000000;
                uint32_t d = hz > 486000000 ? hz - 486000000 : 486000000 - hz;
                fcSweep_read(&sw, k, d < 9000 ? -40 : tv ? -62 : -120);
            }
        } while (us / 1000 - sw.since < FCSWEEP_GROUP_MS);
        found = fcSweep_endCall(&sw, us / 1000);
    }
    REQUIRE(found);
    REQUIRE(fastCopy_channel(sw.found) == 486000000);
}

TEST_CASE("Fast copy: the skirt of a radio close by is not its frequency",
          "[fast_copy][sweep]")
{
    /* Heard 700 kHz off, at the edge of the range, stronger towards it */
    static struct fcSweep s;
    const uint32_t tx = 462700000;
    long long now = 0;
    auto level = [&](uint32_t hz, bool wide) {
        double off = (hz > tx ? hz - tx : tx - hz) / 1000.0;
        double half = wide ? 12.5 : 6.25;
        double dbm = -30 - (off > half ? 0.35 * (off - half) : 0);
        return (rssi_t)(dbm < -120 ? -120 : dbm);
    };
    fcSweep_init(&s, 462550000, 462500000, 463000000, now);
    s.best = level(462550000, true);
    s.bestHz = 462550000;
    fcSweep_startFine(&s, now);
    bool done = false;
    while (!done && now < 20000) {
        fcSweep_beginCall(&s, now);
        for (int r = 0; r < 3; r++)
            for (int k = 0; k < s.n; k++)
                fcSweep_read(&s, k, level(s.hz[k], s.wide));
        now += FCSWEEP_GROUP_MS;
        done = fcSweep_endCall(&s, now);
    }
    REQUIRE(done);
    REQUIRE(s.found >= tx - 5000);
    REQUIRE(s.found <= tx + 5000);
}

/*
 * What the C62 read on 2026-12-24, a radio keyed next to it: right after a
 * retune little of the signal, all of it only when staying there
 */
static rssi_t asRead(uint32_t hz, bool wide, bool stayed, bool keyed,
                     uint32_t tx, unsigned &seed)
{
    seed = seed * 1103515245u + 12345u;
    int jitter = (int)((seed >> 16) % 9) - 4;
    uint32_t half = wide ? 9000 : 6000;
    uint32_t d = (hz > tx) ? hz - tx : tx - hz;
    int real = -118;
    /* 60 base stations, -85 dBm */
    uint32_t b = (hz - 460012500u) % 325000u;
    if (b > 162500)
        b = 325000 - b;
    if (b <= half)
        real = -85;
    if (keyed) {
        int r = d <= half ? 5 : d <= half + 5000 ? -30 : d < 30000 ? -55 : -118;
        real = r > real ? r : real;
    }
    if (stayed)
        return (rssi_t)(real + jitter / 2);
    if (!wide)
        return (rssi_t)(-139 + jitter / 2);
    return (rssi_t)((real > -20 ? -101 : real > -60 ? -108 : real > -90 ? -112
                                                                       : -130)
                    + jitter);
}

TEST_CASE("Fast copy: a radio keyed meanwhile, read as the C62 reads",
          "[fast_copy][sweep]")
{
    /* 460-480 MHz; the radio is keyed `key` ms after the search began */
    long long worst[2] = { 0, 0 };
    unsigned seed = 1;
    for (int listed = 0; listed < 2; listed++)
        for (uint32_t start : { 462562500u, 470000000u, 461237500u })
            for (long long key = 0; key < 12000; key += 370) {
                static struct fcSweep s;
                const uint32_t tx = 462700000;
                long long us = 0;
                bool done = false;
                uint32_t tuned = 0;
                bool width = false;
                fcSweep_init(&s, start, 460000000, 480000000, 0);
                if (listed) {
                    fcSweep_addKnown(&s, 467000000);
                    fcSweep_addKnown(&s, tx);
                    fcSweep_startList(&s, 0);
                }
                while (!done && us / 1000 < key + 12000) {
                    fcSweep_beginCall(&s, us / 1000);
                    do {
                        for (int k = 0; k < s.n; k++) {
                            bool stay = tuned == s.hz[k] && width == s.wide;
                            us += stay ? 700 : 2000;
                            bool on = us / 1000 >= key && us / 1000 % 60 < 27;
                            fcSweep_read(&s, k,
                                         asRead(s.hz[k], s.wide, stay, on, tx,
                                                seed));
                            tuned = s.hz[k];
                            width = s.wide;
                        }
                    } while (us / 1000 - s.since < FCSWEEP_GROUP_MS);
                    done = fcSweep_endCall(&s, us / 1000);
                }
                INFO("start " << start << " keyed at " << key << " found "
                              << s.found);
                REQUIRE(done);
                REQUIRE(fastCopy_channel(s.found) == tx);
                if (us / 1000 - key > worst[listed])
                    worst[listed] = us / 1000 - key;
            }
    printf("fast copy: keyed while searching 460-480, found in %lld ms at "
           "most, on a listed channel %lld ms\n", worst[0], worst[1]);
    REQUIRE(worst[0] < 9000);
    REQUIRE(worst[1] < 2500);
}
