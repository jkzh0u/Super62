/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The VFO scan's range and its sweep (core/scan_sweep.h, scan_look.c) on a
 * simulated band: stations of a strength and a width, two receive filters, a
 * signal strength that needs time to rise after a retune, noise, and a clock
 * that the waits and the bus move.
 */

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "core/scan_look.h"
#include "core/scan_sweep.h"
#include "interfaces/delays.h"
#include "interfaces/radio.h"

struct Station {
    uint32_t hz;
    float dbm;
    uint32_t half = 4000; /**< Half the width it is sent with, Hz */
    bool bursts = false;
};

static std::vector<Station> air;
static float noiseDbm = -125;
static long long us, tunedAt;
static uint32_t tuned;
static bool coarse, raised;
static long looks, fine, stops;
static uint32_t lowest, highest;
static uint32_t rnd = 1;
static bool asLogged;
/** A radio next to this one: what of it is heard 12.5 and 25 kHz below and
 * above, dB; the receiver is overloaded */
static const float *spill;

/** One write or read of a BK4819 register on the C62's bus, us */
static const int BUS_US = 115;

static float jitter()
{
    rnd = rnd * 1664525u + 1013904223u;
    return ((rnd >> 16) % 1000) / 1000.0f - 0.5f;
}

/** What gets through the filter `off` away from its middle, dB */
static float filterDb(uint32_t off)
{
    float past = (float)off - (coarse ? 9000.0f : 6000.0f);
    if (past <= 0)
        return 0;
    float db = past * 0.012f; /* 12 dB a kHz */
    float most = (off > 50000) ? (asLogged ? 130 : 90) : 65;
    return (db > most) ? -most : -db;
}

static float received()
{
    double mw = std::pow(10, (noiseDbm + (coarse ? 3 : 0)) / 10);
    for (const Station &s : air) {
        if (s.bursts && (us / 100) % 600 >= 275)
            continue;
        double part = 0;
        int64_t at = ((int64_t)tuned - s.hz) / 6250;
        if (spill != nullptr && s.dbm > -50 && std::llabs(at) <= 4) {
            static const int slot[] = { 0, 0, 1, 1, -1, 2, 2, 3, 3 };
            int i = slot[at + 4];
            part = (i < 0) ? 1 : std::pow(10, spill[i] / 10);
            mw += std::pow(10, s.dbm / 10) * part;
            continue;
        }
        for (int k = -4; k <= 4; k++) {
            int64_t off = (int64_t)s.hz + k * (int64_t)s.half / 4 - tuned;
            part += std::pow(10, filterDb((uint32_t)std::llabs(off)) / 10) / 9;
        }
        mw += std::pow(10, s.dbm / 10) * part;
    }
    /* Rises with 400 us after the retune */
    mw *= 1 - std::exp(-(double)(us - tunedAt) / 400);
    float dbm = (float)(10 * std::log10(mw + 1e-20)) + 2 * jitter();
    /* As the C62 on 2026-12-24: 1.5 ms after a retune nothing reads -139
     * and a radio next to it -100, then it comes up over some ms */
    if (asLogged) {
        float ms = (us - tunedAt) / 1000.0f;
        float low = coarse ? -135 + (dbm + 118) * 0.28f : -139;
        if (ms < 5)
            dbm = low + (dbm - low) * (ms < 1.8f ? 0 : (ms - 1.8f) / 3.2f);
    }
    return dbm;
}

extern "C" {
void delayUs(unsigned int t)
{
    us += (t + 99) / 100 * 100 + 50;
}
void sleepFor(unsigned int s, unsigned int ms)
{
    us += s * 1000000LL + ms * 1000LL;
}
long long getTick()
{
    return us / 1000;
}
void radio_scanLookStart()
{
}
void radio_scanLookTune(uint32_t, bool)
{
}
void radio_scanSweepTune(uint32_t hz, bool c)
{
    us += 3 * BUS_US;
    tuned = hz;
    tunedAt = us;
    if (hz < lowest)
        lowest = hz;
    if (hz > highest)
        highest = hz;
    coarse = c;
    (c ? looks : fine)++;
}
void radio_scanLookStop()
{
    stops++;
}
void radio_scanLookDrop()
{
}
void radio_sweepPriority(bool on)
{
    raised = on;
}
rssi_t radio_getRssi()
{
    us += BUS_US;
    return (rssi_t)std::lround(received());
}
}

static const rssi_t OPEN = -108;
static const uint32_t LO = 440000000, HI = 442000000;

static scanSweep range(uint32_t lo, uint32_t hi, uint32_t step, int dir = 1)
{
    scanSweep s = {};
    s.lo = lo;
    s.hi = hi;
    s.step = step;
    s.start = (dir > 0) ? lo : hi;
    s.open = OPEN;
    s.dir = (int8_t)dir;
    return s;
}

/** @return where it stops, 0 for nowhere in `ms` */
static uint32_t sweep(const scanSweep &s, long long ms = 6000)
{
    int hit;
    looks = fine = 0;
    lowest = UINT32_MAX;
    highest = 0;
    scanLook_startSweep(&s);
    long long end = us + ms * 1000;
    while (us < end) {
        REQUIRE(scanLook_run());
        if (scanLook_result(&hit)) {
            REQUIRE(hit == 0);
            return scanLook_sweepHit();
        }
    }
    return 0;
}

TEST_CASE("Scan range: what can be typed", "[scan]")
{
    REQUIRE(scanRange_typed("446") == 446000000);
    REQUIRE(scanRange_typed("4460062") == 446006200);
    REQUIRE(scanRange_typed("446006250") == 446006250);
    REQUIRE(scanRange_typed("0225") == 22500000);
    REQUIRE(scanRange_typed("") == 0);
    REQUIRE(scanRange_typed("000") == 0);

    auto check = [](uint32_t lo, uint32_t hi) {
        return scanRange_check(lo, hi, 12500, 18000000, 600000000);
    };
    REQUIRE(check(440000000, 450000000) == SCAN_RANGE_OK);
    REQUIRE(check(18000000, 600000000) == SCAN_RANGE_OK);
    REQUIRE(check(150000000, 450000000) == SCAN_RANGE_OK);
    REQUIRE(check(17999999, 450000000) == SCAN_RANGE_LIMITS);
    REQUIRE(check(440000000, 600000001) == SCAN_RANGE_LIMITS);
    REQUIRE(check(450000000, 440000000) == SCAN_RANGE_BACKWARD);
    REQUIRE(check(440000000, 440000000) == SCAN_RANGE_NARROW);
    REQUIRE(check(440000000, 440012500) == SCAN_RANGE_OK);
}

TEST_CASE("Scan range: its steps", "[scan]")
{
    scanRaster r;
    scanRaster_init(&r, 440000000, 440100000, 12500, 0);
    REQUIRE(r.n == 9);
    REQUIRE(scanRaster_hz(&r, 8) == 440100000);
    REQUIRE(scanRaster_index(&r, 440030000) == 2);
    REQUIRE(scanRaster_index(&r, 100) == 0);
    REQUIRE(scanRaster_index(&r, 500000000) == 8);
    /* Through a VFO that is between them */
    scanRaster_init(&r, 440000000, 440100000, 12500, 440031250);
    REQUIRE(r.base == 440006250);
    REQUIRE(r.n == 8);
    REQUIRE(scanRaster_hz(&r, 2) == 440031250);

    /* 8.33 kHz: the airband's lines, not multiples of a rounded step */
    scanRaster_init(&r, 118000000, 137000000, FREQ_STEP_8K33, 0);
    REQUIRE(r.n == 2281);
    for (int32_t i = 0; i < r.n; i++) {
        REQUIRE(scanRaster_hz(&r, i) == freqStep_line833(r.base + i));
        REQUIRE(scanRaster_index(&r, scanRaster_hz(&r, i)) == i);
    }
    REQUIRE(scanRaster_hz(&r, 0) == 118000000);
    REQUIRE(scanRaster_hz(&r, r.n - 1) == 137000000);

    REQUIRE(scanSweep_cell(12500) == 2);
    REQUIRE(scanSweep_cell(25000) == 1);
    REQUIRE(scanSweep_cell(5000) == 3);
    REQUIRE(scanSweep_cell(1000) == 13);
    REQUIRE(scanSweep_cell(1000) + 4 * SCAN_SWEEP_SAME_HZ / 1000
            <= SCAN_SWEEP_FINE_MAX);
}

TEST_CASE("Sweep: a weak station on any step, up and down", "[scan]")
{
    for (uint32_t step : { 2500u, 5000u, 6250u, FREQ_STEP_8K33, 12500u,
                           25000u }) {
        scanRaster r;
        scanRaster_init(&r, LO, LO + 400000, step, LO);
        for (int dir : { 1, -1 })
            for (int32_t i = 0; i < r.n; i++) {
                uint32_t hz = scanRaster_hz(&r, i);
                air = { { hz, OPEN + 2 } };
                INFO("step " << step << " dir " << dir << " at " << hz);
                uint32_t at = sweep(range(LO, LO + 400000, step, dir), 3000);
                REQUIRE(at != 0);
                /* Finer than the filter: near enough to hear it */
                uint32_t off = (at > hz) ? at - hz : hz - at;
                if (step >= 5000)
                    REQUIRE(off == 0);
                else
                    REQUIRE(off <= 2500);
            }
    }
}

TEST_CASE("Sweep: a strong station is found on its own frequency", "[scan]")
{
    for (float dbm : { -90.0f, -70.0f, -50.0f, -30.0f })
        for (uint32_t step : { 5000u, 6250u, 12500u, 25000u })
            for (int dir : { 1, -1 })
                for (int i = 0; i < 4; i++) {
                    uint32_t hz = LO + 1000000 + i * step;
                    air = { { hz, dbm } };
                    INFO(dbm << " dBm, step " << step << " dir " << dir
                             << " at " << hz);
                    REQUIRE(sweep(range(LO, HI, step, dir)) == hz);
                }
}

TEST_CASE("Sweep: a strong one off the steps does not stop it beside", "[scan]")
{
    /* Just outside the range: what leaks in is not a station */
    air = { { HI + 25000, -35 } };
    REQUIRE(sweep(range(LO, HI, 12500), 5000) == 0);
    REQUIRE(looks > 1000);
    air = { { LO - 25000, -35 } };
    REQUIRE(sweep(range(LO, HI, 12500), 5000) == 0);
}

TEST_CASE("Sweep: weak stations beside a strong one", "[scan]")
{
    const uint32_t strong = LO + 1000000;
    for (int dir : { 1, -1 })
        for (uint32_t off : { 25000u, 37500u, 50000u }) {
            INFO("dir " << dir << " off " << off);
            uint32_t weak = (dir > 0) ? strong - off : strong + off;
            air = { { strong, -70 }, { weak, OPEN + 4 } };
            scanSweep s = range(LO, HI, 12500, dir);
            REQUIRE(sweep(s) == weak);
            /* Going on from it */
            s.start = s.left = weak;
            REQUIRE(sweep(s) == strong);
            /* And around */
            s.start = s.left = strong;
            REQUIRE(sweep(s) == weak);
        }
}

TEST_CASE("Sweep: going on, not back onto the same station", "[scan]")
{
    air = { { LO + 1000000, -60 } };
    for (int dir : { 1, -1 }) {
        scanSweep s = range(LO, HI, 12500, dir);
        s.start = s.left = LO + 1000000;
        long long t0 = us;
        /* The only one: found again, once around the range */
        REQUIRE(sweep(s) == LO + 1000000);
        REQUIRE(us - t0 > 100000);
    }
}

TEST_CASE("Sweep: television is passed over", "[scan]")
{
    for (float dbm : { -60.0f, -80.0f, -95.0f }) {
        INFO(dbm << " dBm in a channel");
        air.clear();
        for (int i = 0; i < 80; i++)
            air.push_back({ LO + 400000 + i * 12500u, dbm, 6250 });
        REQUIRE(sweep(range(LO, HI, 12500), 5000) == 0);
        /* A station after it */
        air.push_back({ LO + 1800000, OPEN + 4 });
        REQUIRE(sweep(range(LO, HI, 12500), 5000) == LO + 1800000);
    }
}

TEST_CASE("Sweep: a squelch in the noise does not stop it for long", "[scan]")
{
    air.clear();
    noiseDbm = OPEN - 1;
    sweep(range(LO, HI, 12500), 5000);
    /* It may stop now and then, but most of the time it moves */
    REQUIRE(looks > fine / 4);
    noiseDbm = -125;
}

TEST_CASE("Sweep: DMR's bursts, whenever it comes by", "[scan]")
{
    for (int phase = 0; phase < 60; phase++) {
        us += 1000;
        air = { { LO + 100000, OPEN + 4, 4000, true } };
        scanSweep s = range(LO, LO + 200000, 12500);
        s.tdma = true;
        INFO("phase " << phase);
        REQUIRE(sweep(s) == LO + 100000);
    }
}

TEST_CASE("Sweep: broadcast FM left out, nothing beyond the range", "[scan]")
{
    air = { { 98100000, -40, 75000 } };
    scanSweep s = range(87000000, 109000000, 25000);
    s.holeLo = SCAN_SWEEP_BCAST_LO;
    s.holeHi = SCAN_SWEEP_BCAST_HI;
    REQUIRE(sweep(s, 2000) == 0);
    s.dir = -1;
    REQUIRE(sweep(s, 2000) == 0);

    air.clear();
    REQUIRE(sweep(range(LO, HI, 12500), 5000) == 0);
    REQUIRE(lowest >= LO);
    REQUIRE(highest <= HI);
}

TEST_CASE("Sweep: how fast", "[scan]")
{
    air.clear();
    REQUIRE(sweep(range(400000000, 480000000, 12500), 5000) == 0);
    double perLook = 5000.0 / looks;
    INFO("ms per look " << perLook << ", closer looks " << fine);
    /* Two channels of 12.5 kHz a look: 900 a second and more */
    REQUIRE(2000 / perLook > 900);
    REQUIRE(fine < looks / 50);
    /* What the screen says it takes */
    double said = scanSweep_passMs(400000000, 480000000, 12500, false);
    REQUIRE(std::fabs(said - perLook * 3200) < 0.1 * said);
}

TEST_CASE("Sweep: the priority is given back", "[scan]")
{
    air.clear();
    sweep(range(LO, HI, 12500), 500);
    REQUIRE(raised);
    REQUIRE(scanLook_keeps());
    scanLook_stop();
    long before = stops;
    REQUIRE_FALSE(scanLook_run());
    REQUIRE(stops == before + 1);
    REQUIRE_FALSE(raised);
    REQUIRE_FALSE(scanLook_active());

    scanSweep s = range(LO, HI, 12500);
    scanLook_startSweep(&s);
    scanLook_run();
    REQUIRE(raised);
    /* Another mode, or a channel */
    scanLook_retuned();
    REQUIRE_FALSE(raised);
    scanLook_stop();
    REQUIRE_FALSE(scanLook_run());
}

TEST_CASE("Sweep: DMR at a scanner's pace, and what it passes over", "[scan]")
{
    air.clear();
    scanSweep s = range(460000000, 480000000, 12500);
    s.tdma = true;
    REQUIRE(sweep(s, 20000) == 0);
    double pass = 20000.0 / looks * 3 * 801;
    double said = scanSweep_passMs(460000000, 480000000, 12500, true);
    printf("sweep: DMR, 460 to 480 MHz in about %.1f s, said %.1f s\n",
           pass / 1000, said / 1000);
    REQUIRE(said < 5000);
    REQUIRE(std::fabs(said - pass) < 0.25 * said);

    /* Another mode's carrier, received already: on to the DMR radio */
    air = { { 461012500, -80 }, { 462700000, -90, 4000, true } };
    REQUIRE(sweep(s, 5000) == 461012500);
    s.nSkip = 1;
    s.skip[0] = 461012500;
    REQUIRE(sweep(s, 5000) == 462700000);
    s.dir = -1;
    s.start = s.hi;
    REQUIRE(sweep(s, 8000) == 462700000);
}

TEST_CASE("Sweep: readings as low after a retune as the C62's", "[scan]")
{
    asLogged = true;
    noiseDbm = -118;
    for (bool tdma : { true, false }) {
        for (uint32_t hz : { 462700000u, 460012500u, 468887500u }) {
            for (float dbm : { 5.0f, -60.0f, -80.0f }) {
                air = { { hz, dbm, 4000, tdma } };
                scanSweep s = range(460000000, 470000000, 12500);
                s.tdma = tdma;
                long long t0 = us;
                INFO("tdma " << tdma << " at " << hz << ", " << dbm);
                REQUIRE(sweep(s, 6000) == hz);
                REQUIRE(us - t0 < 6000000);
            }
        }
        air.clear();
        scanSweep s = range(460000000, 470000000, 12500);
        s.tdma = tdma;
        REQUIRE(sweep(s, 6000) == 0);
    }
    asLogged = false;
    noiseDbm = -125;
}

TEST_CASE("Sweep: a radio next to this one, heard beside its channel", "[scan]")
{
    /* 25 and 12.5 kHz below, 12.5 and 25 above. The first as in the log of
     * 2026-12-25: 462.5625 at -21 dBm, 462.575 at -24, where it stopped */
    static const float heard[][4] = {
        { -46, -32, -3, -51 }, { -51, -3, -32, -46 },  { -52, -46, -10, -50 },
        { -64, -28, -28, -45 }, { -58, -53, -22, -54 }, { -40, -8, -8, -40 },
    };
    asLogged = true;
    noiseDbm = -118;
    for (const auto &h : heard)
        for (int dir : { 1, -1 })
            for (bool tdma : { true, false })
                for (uint32_t hz : { 462562500u, 462575000u, 462700000u }) {
                    INFO("above " << h[2] << " below " << h[1] << " dir "
                                  << dir << " tdma " << tdma << " at " << hz);
                    spill = h;
                    air = { { hz, -21, 4000, tdma } };
                    scanSweep s = range(460000000, 465000000, 12500, dir);
                    s.tdma = tdma;
                    REQUIRE(sweep(s, 5000) == hz);
                    /* No call on it: nor is there one beside it */
                    s.nSkip = 1;
                    s.skip[0] = hz;
                    REQUIRE(sweep(s, 5000) == 0);
                }
    spill = nullptr;
    asLogged = false;
    noiseDbm = -125;
}
