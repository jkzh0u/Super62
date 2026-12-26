/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The scan's quick look (core/scan_look.h), on a receiver that has a signal
 * strength for each frequency and a clock that only the waits move.
 */

#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <vector>
#include "core/scan_look.h"
#include "interfaces/radio.h"
#include "interfaces/delays.h"

static long long us;
static uint32_t tuned;
static int starts, stops;
static std::vector<uint32_t> visited;
static std::function<rssi_t(uint32_t hz)> signal_ = [](uint32_t) { return 0; };

extern "C" {
void delayUs(unsigned int t)
{
    us += t;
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
    starts++;
}
void radio_scanLookTune(uint32_t hz, bool)
{
    us += 600; /* Five registers on the C62's bus */
    tuned = hz;
    visited.push_back(hz);
}
void radio_scanLookStop()
{
    stops++;
}
void radio_scanSweepTune(uint32_t hz, bool)
{
    tuned = hz;
}
void radio_scanLookDrop()
{
}
void radio_sweepPriority(bool)
{
}
rssi_t radio_getRssi()
{
    return signal_(tuned);
}
}

static const rssi_t OPEN = -108;

static std::vector<scanLookItem> channels(int n, bool tdma = false)
{
    std::vector<scanLookItem> v;
    for (int i = 0; i < n; i++)
        v.push_back({ 446000000u + i * 12500u, OPEN, false, tdma });
    return v;
}

/** Runs the batch to its end. @return the hit, -1 for none */
static int runBatch()
{
    int hit = -2;
    for (int i = 0; i < 1000 && !scanLook_result(&hit); i++)
        REQUIRE(scanLook_run());
    REQUIRE(hit != -2);
    return hit;
}

TEST_CASE("Look: one channel's readings", "[scan]")
{
    scanLookReads r = {};
    /* Right after the retune a signal reads far too low: not empty until
     * it has had time to come up */
    REQUIRE(scanLook_judge(&r, OPEN - 25, 0, OPEN, false) == SCAN_LOOK_MORE);
    REQUIRE(scanLook_judge(&r, OPEN - 25, SCAN_LOOK_RISE_MS, OPEN, false)
            == SCAN_LOOK_EMPTY);

    /* A signal: twice above */
    r = {};
    REQUIRE(scanLook_judge(&r, OPEN + 1, 0, OPEN, false) == SCAN_LOOK_MORE);
    REQUIRE(scanLook_judge(&r, OPEN + 1, 1, OPEN, false) == SCAN_LOOK_BUSY);

    /* A spike */
    r = {};
    REQUIRE(scanLook_judge(&r, OPEN + 2, 0, OPEN, false) == SCAN_LOOK_MORE);
    REQUIRE(scanLook_judge(&r, OPEN - 9, 1, OPEN, false) == SCAN_LOOK_MORE);
    REQUIRE(scanLook_judge(&r, OPEN - 9, 2, OPEN, false) == SCAN_LOOK_MORE);
    REQUIRE(scanLook_judge(&r, OPEN - 9, SCAN_LOOK_RISE_MS, OPEN, false)
            == SCAN_LOOK_EMPTY);

    /* Still rising when first read */
    r = {};
    REQUIRE(scanLook_judge(&r, OPEN - 3, 0, OPEN, false) == SCAN_LOOK_MORE);
    REQUIRE(scanLook_judge(&r, OPEN + 1, 1, OPEN, false) == SCAN_LOOK_MORE);
    REQUIRE(scanLook_judge(&r, OPEN + 1, 2, OPEN, false) == SCAN_LOOK_BUSY);

    /* On the edge, never twice above: received to be sure */
    r = {};
    REQUIRE(scanLook_judge(&r, OPEN, 0, OPEN, false) == SCAN_LOOK_MORE);
    REQUIRE(scanLook_judge(&r, OPEN + 1, 1, OPEN, false) == SCAN_LOOK_MORE);
    REQUIRE(scanLook_judge(&r, OPEN, 2, OPEN, false) == SCAN_LOOK_MORE);
    REQUIRE(scanLook_judge(&r, OPEN, SCAN_LOOK_RISE_MS, OPEN, false)
            == SCAN_LOOK_BUSY);
}

TEST_CASE("Look: a batch, each channel once, about 11 ms each", "[scan]")
{
    auto ch = channels(SCAN_LOOK_MAX);
    signal_ = [](uint32_t) { return (rssi_t)-125; };
    visited.clear();
    scanLook_start(ch.data(), ch.size());
    long long t0 = us;
    REQUIRE(runBatch() == -1);
    REQUIRE(visited.size() == ch.size());
    REQUIRE((us - t0) / 1000 <= SCAN_LOOK_MAX * SCAN_LOOK_COST_MS);

    /* A weak signal, 1 dB over the squelch, wherever it is */
    for (unsigned at = 0; at < ch.size(); at++) {
        signal_ = [&](uint32_t hz) {
            return (rssi_t)((hz == ch[at].hz) ? OPEN + 1 : -125);
        };
        scanLook_start(ch.data(), ch.size());
        REQUIRE(runBatch() == (int)at);
    }
    scanLook_stop();
    REQUIRE_FALSE(scanLook_run());
    REQUIRE_FALSE(scanLook_active());
}

TEST_CASE("Look: a DMR radio's bursts, whenever the look comes", "[scan]")
{
    auto dmr = channels(3, true);
    for (int phase = 0; phase < 60; phase++) {
        long long t0 = us;
        signal_ = [&](uint32_t hz) {
            bool burst = ((us - t0) / 100 + phase * 10) % 600 < 275;
            return (rssi_t)((hz == dmr[1].hz && burst) ? -90 : -125);
        };
        INFO("phase " << phase);
        scanLook_start(dmr.data(), dmr.size());
        REQUIRE(runBatch() == 1);
    }
    scanLook_stop();
    scanLook_run();
}

TEST_CASE("Look: a new batch, a retune and the end", "[scan]")
{
    auto a = channels(SCAN_LOOK_MAX);
    std::vector<scanLookItem> b = { { 155000000u, OPEN, true, false } };
    signal_ = [](uint32_t hz) {
        return (rssi_t)(hz < 200000000u ? -80 : -125);
    };
    int hit;

    /* Dropped half way for another: its result is the other's */
    scanLook_start(a.data(), a.size());
    REQUIRE(scanLook_run());
    REQUIRE_FALSE(scanLook_result(&hit));
    scanLook_start(b.data(), b.size());
    REQUIRE_FALSE(scanLook_result(&hit));
    REQUIRE(runBatch() == 0);

    /* The receiver set up in between: made ready again */
    int s = starts;
    scanLook_start(a.data(), a.size());
    scanLook_retuned();
    REQUIRE(runBatch() == -1);
    REQUIRE(starts == s + 1);

    /* Stopped: receiving again, once */
    int e = stops;
    scanLook_stop();
    REQUIRE(scanLook_active());
    REQUIRE_FALSE(scanLook_run());
    REQUIRE_FALSE(scanLook_run());
    REQUIRE(stops == e + 1);

    /* The UI gone after a batch: the receiver is given back */
    scanLook_start(b.data(), b.size());
    REQUIRE(runBatch() == 0);
    int n = 0;
    while (scanLook_run() && n < 10000)
        n++;
    REQUIRE(n < 10000);
    REQUIRE(stops == e + 2);
}
