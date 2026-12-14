/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Fast copy of a DMR radio: the sweep finds a bursting transmitter by its
 * signal strength, read every 10 ms as on the rtx thread.
 */

#include <cstdlib>
#include <catch2/catch_test_macros.hpp>
#include "core/fast_copy.h"
#include "core/fast_copy_sweep.h"

static const uint32_t LO = 400000000, HI = 480000000;

/* A radio next to this one: 30 ms bursts every 60 ms, -36 dBm on channel.
 * With the filter's skirts: what the receiver reads tuned to hz. */
static rssi_t heard(uint32_t radio, uint32_t hz, bool wide, long long t,
                    long long phase)
{
    if (radio == 0 || ((t + phase) % 60) >= 30)
        return -98;
    uint32_t d = (hz > radio) ? hz - radio : radio - hz;
    uint32_t half = wide ? 12500 : 6250;
    rssi_t r;
    if (d < half)
        r = -36 - (rssi_t)(d * 2 / half); /* Flat-ish top */
    else if (d < 2 * half)
        r = -66;
    else
        r = -98;
    return r;
}

struct run {
    bool found;
    uint32_t hz;
    long long ms;
    uint16_t passes;
};

/* As on the radio: each read takes visitMs (retune, settle, SPI), then the
 * rtx thread sleeps 10 ms */
static run sweepFor(uint32_t radio, uint32_t start, long long phase,
                    long long limitMs, long long visitMs = 2)
{
    struct fcSweep s;
    long long t = 0;
    fcSweep_init(&s, start, LO, HI, t);
    while (t < limitMs) {
        for (int k = 0; k < s.n; k++) {
            t += visitMs;
            fcSweep_read(&s, k, heard(radio, s.hz[k], s.wide, t, phase));
        }
        if (fcSweep_endCall(&s, t))
            return { true, s.found, t, s.passes };
        t += 10;
    }
    return { false, 0, limitMs, s.passes };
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
                                400012500 };
    for (uint32_t radio : radios) {
        for (long long phase = 0; phase < 60; phase += 7) {
            run r = sweepFor(radio, 446000000, phase, 400000);
            run slow = sweepFor(radio, 446000000, phase, 400000, 3);
            INFO("radio " << radio << " phase " << phase);
            REQUIRE(r.found);
            REQUIRE(fastCopy_channel(r.hz) == radio);
            REQUIRE(r.passes == 0);
            /* Slower reads: each step still seen within a burst */
            REQUIRE(slow.found);
            REQUIRE(fastCopy_channel(slow.hz) == radio);
        }
    }
}

TEST_CASE("Fast copy sweep near the start is quick", "[fastcopy]")
{
    /* 1 MHz away: 80 coarse steps, the steps past it and the fine ones */
    run r = sweepFor(447000000, 446000000, 0, 60000);
    REQUIRE(r.found);
    REQUIRE(r.ms < 3000);
    /* The whole band (80 MHz, 3200 steps) in under a minute */
    r = sweepFor(479987500, 446000000, 0, 120000);
    REQUIRE(r.found);
    REQUIRE(r.ms < 60000);
}

TEST_CASE("Fast copy sweep with nothing keeps looking", "[fastcopy]")
{
    run r = sweepFor(0, 446000000, 0, 300000);
    REQUIRE_FALSE(r.found);
    REQUIRE(r.passes >= 1);
}
