/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Range scan and Dual-Watch (core/scan_watch.h).
 */

#include <catch2/catch_test_macros.hpp>
#include <string>
#include "core/scan_watch.h"

TEST_CASE("Range scan steps within its range, around at the ends",
          "[scan]")
{
    const uint32_t lo = 462550000, hi = 462725000, st = 25000;

    REQUIRE(scanRange_next(462550000, 1, st, lo, hi) == 462575000);
    REQUIRE(scanRange_next(462700000, 1, st, lo, hi) == 462725000);
    REQUIRE(scanRange_next(462725000, 1, st, lo, hi) == lo);
    REQUIRE(scanRange_next(462575000, -1, st, lo, hi) == 462550000);
    REQUIRE(scanRange_next(462550000, -1, st, lo, hi) == hi);

    // Outside the range: to its start going up, its end going down
    REQUIRE(scanRange_next(446000000, 1, st, lo, hi) == lo);
    REQUIRE(scanRange_next(470000000, -1, st, lo, hi) == hi);

    // Every frequency of a pass, once, back to the start
    uint32_t f = lo;
    int n = 0;
    do {
        f = scanRange_next(f, 1, st, lo, hi);
        n++;
    } while (f != lo && n < 100);
    REQUIRE(n == 8);
}

/* Runs Dual-Watch for ms with the squelch as open(t, there) says */
template <typename F>
static int watch(struct dualWatch *d, long long &t, long long ms, bool on,
                 bool tx, F open, bool &there)
{
    int looks = 0;
    for (long long end = t + ms; t < end; t += 100) {
        bool was = there;
        there = dualWatch_tick(d, t, on, tx, open(t, there));
        if (there && !was)
            looks++;
    }
    return looks;
}

TEST_CASE("Dual-Watch looks now and then, and goes back when quiet",
          "[scan]")
{
    struct dualWatch d;
    long long t = 0;
    bool there = false;
    dualWatch_init(&d, t);

    auto quiet = [](long long, bool) { return false; };
    int looks = watch(&d, t, 10000, true, false, quiet, there);
    // One look every DW_INTERVAL_MS plus the look itself
    REQUIRE(looks >= 3);
    REQUIRE(looks <= 5);
    REQUIRE(d.phase != DW_HOLD);
}

TEST_CASE("Dual-Watch stays on a signal it finds, then comes back",
          "[scan]")
{
    struct dualWatch d;
    long long t = 0;
    bool there = false;
    dualWatch_init(&d, t);

    // The watched frequency busy from 1 s to 6 s
    auto busy = [](long long now, bool on) {
        return on && now >= 1000 && now < 6000;
    };
    watch(&d, t, 3000, true, false, busy, there);
    REQUIRE(there);
    REQUIRE(d.phase == DW_HOLD);

    watch(&d, t, 3000, true, false, busy, there); // to 6 s
    REQUIRE(there);

    // Quiet: back once DW_HOLD_MS has gone by
    watch(&d, t, DW_HOLD_MS + 200, true, false, busy, there);
    REQUIRE(!there);
    REQUIRE(d.phase != DW_HOLD);
}

TEST_CASE("Dual-Watch does not look while the channel is heard",
          "[scan]")
{
    struct dualWatch d;
    long long t = 0;
    bool there = false;
    dualWatch_init(&d, t);

    auto channelBusy = [](long long, bool on) { return !on; };
    int looks = watch(&d, t, 10000, true, false, channelBusy, there);
    REQUIRE(looks == 0);
    REQUIRE(!there);
}

TEST_CASE("Dual-Watch: transmitting answers there, or stays home",
          "[scan]")
{
    struct dualWatch d;
    long long t = 0;
    bool there = false;
    auto busy = [](long long, bool on) { return on; };

    // Stopped there: PTT keeps it there
    dualWatch_init(&d, t);
    watch(&d, t, 3000, true, false, busy, there);
    REQUIRE(d.phase == DW_HOLD);
    watch(&d, t, 5000, true, true, busy, there);
    REQUIRE(there);

    // Only looking: PTT brings it back at once
    dualWatch_init(&d, t);
    there = false;
    auto quiet = [](long long, bool) { return false; };
    while (!there) {
        there = dualWatch_tick(&d, t, true, false, quiet(t, there));
        t += 100;
    }
    REQUIRE(d.phase == DW_PEEK);
    REQUIRE(!dualWatch_tick(&d, t, true, true, false));

    // Turned off: back, and stays
    dualWatch_init(&d, t);
    watch(&d, t, 3000, true, false, busy, there);
    REQUIRE(there);
    REQUIRE(!dualWatch_tick(&d, t, false, false, true));
}

TEST_CASE("Triple-Watch looks at both others in each round", "[scan]")
{
    struct dualWatch d;
    dualWatch_init(&d, 0);
    long long at[3] = { 0, 0, 0 };
    uint8_t last = 0;
    char order[16] = "";
    size_t n = 0;

    for (long long t = 0; t < 7700; t += 50) {
        uint8_t on = multiWatch_tick(&d, t, 2, true, false, false);
        REQUIRE(on <= 2);
        at[on] += 50;
        if (on != last && n + 1 < sizeof(order))
            order[n++] = (char)('0' + on);
        last = on;
    }
    order[n] = '\0';
    // Channel, the second, the third, the channel again
    REQUIRE(std::string(order) == "120120120");
    REQUIRE(at[0] > 3 * (at[1] + at[2]));
}

TEST_CASE("Triple-Watch stays on the third while it is heard", "[scan]")
{
    struct dualWatch d;
    dualWatch_init(&d, 0);
    uint8_t on = 0;
    long long since = -1, until = -1;

    for (long long t = 0; t < 14000; t += 50) {
        bool open = (on == 2) && (t < 8000);
        on = multiWatch_tick(&d, t, 2, true, false, open);
        if (d.phase == DW_HOLD) {
            REQUIRE(on == 2);
            if (since < 0)
                since = t;
            until = t;
        }
    }
    REQUIRE(since > 0);
    REQUIRE(until >= 8000 + DW_HOLD_MS - 100);
    REQUIRE(until < 8000 + DW_HOLD_MS + 100);
    // Answering there keeps it there
    d.phase = DW_HOLD;
    d.other = 2;
    REQUIRE(multiWatch_tick(&d, 20000, 2, true, true, false) == 2);
}
