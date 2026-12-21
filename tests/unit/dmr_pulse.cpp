/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Pulsed DMR transmit (DmrPulse.h): when the amplifier is keyed for a
 * period, and that the modulator is silent outside the burst when pulsed,
 * so the amplifier's ramps carry no modulation.
 */

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>
#include "protocols/DMR/DmrMod.h"
#include "protocols/DMR/DmrPulse.h"

namespace
{

constexpr int N = DMR_MOD_PERIOD_SAMPLES;

/** A period of a random burst; pulsed or with the filler */
std::vector<int16_t> period(bool pulsed, unsigned seed, int periods = 1,
                            int which = 0)
{
    struct dmrMod m;
    dmrMod_init(&m, 20000.0f);
    dmrMod_setPulsed(&m, pulsed);
    std::mt19937 rng(seed);
    std::vector<int16_t> out(N);
    for (int p = 0; p < periods; p++) {
        uint8_t bits[264];
        for (auto &b : bits)
            b = rng() & 1;
        dmrMod_period(&m, bits, out.data());
        if (p == which)
            break;
    }
    return out;
}

int firstNonzero(const std::vector<int16_t> &v)
{
    for (int i = 0; i < (int)v.size(); i++)
        if (v[i] != 0)
            return i;
    return -1;
}

int lastNonzero(const std::vector<int16_t> &v)
{
    for (int i = (int)v.size() - 1; i >= 0; i--)
        if (v[i] != 0)
            return i;
    return -1;
}

} // namespace

TEST_CASE("Pulse times from the first symbol edge and the burst's end")
{
    struct dmrPulseTimes t;
    dmrPulse_times(&t, 0, 1000);
    /* 35 samples = 729 us, 1355 samples = 28229 us */
    CHECK(t.onUs == 729 - 1000);
    CHECK(t.offUs == 28229 + 1000);

    dmrPulse_times(&t, 0, 0);
    CHECK(t.onUs == 729);
    CHECK(t.offUs == 28229);

    /* The offset moves both, either way */
    dmrPulse_times(&t, 2500, 1000);
    CHECK(t.onUs == 729 - 1000 + 2500);
    CHECK(t.offUs == 28229 + 1000 + 2500);
    dmrPulse_times(&t, -3000, 1000);
    CHECK(t.onUs == 729 - 1000 - 3000);
    CHECK(t.offUs == 28229 + 1000 - 3000);

    /* A silly guard is limited, the keyed time stays inside a period */
    dmrPulse_times(&t, 0, 1000000);
    CHECK(t.onUs == 729 - DMR_PULSE_GUARD_MAX_US);
    CHECK(t.offUs == 28229 + DMR_PULSE_GUARD_MAX_US);
    CHECK(t.offUs - t.onUs < 60000);
}

TEST_CASE("The default guard covers the pulse shaping's tails")
{
    struct dmrPulseTimes t;
    dmrPulse_times(&t, 0, 1000);
    int onSample = t.onUs * 48 / 1000;
    int offSample = t.offUs * 48 / 1000;
    for (unsigned seed = 1; seed <= 8; seed++) {
        auto out = period(true, seed);
        CHECK(firstNonzero(out) >= onSample);
        CHECK(lastNonzero(out) <= offSample);
    }
    /* Without a guard the last symbols' tails are keyed off */
    dmrPulse_times(&t, 0, 0);
    auto out = period(true, 1);
    CHECK(lastNonzero(out) > t.offUs * 48 / 1000);
}

TEST_CASE("Pulsed filler is silent, the burst is the same")
{
    for (unsigned seed = 1; seed <= 4; seed++) {
        auto cont = period(false, seed);
        auto puls = period(true, seed);
        /* The first filler symbol (132) starts to count at sample 1320 */
        for (int n = 0; n < 1320; n++)
            REQUIRE(cont[n] == puls[n]);
        /* Burst ends: the last symbol's tail is gone by sample 1391 */
        for (int n = 1400; n < N; n++)
            REQUIRE(puls[n] == 0);
        /* The continuous mode keeps the carrier modulated */
        int busy = 0;
        for (int n = 1500; n < N; n++)
            busy += cont[n] != 0;
        CHECK(busy > N / 4);
    }
}

TEST_CASE("Pulsed periods in a row each start from silence")
{
    struct dmrMod m;
    dmrMod_init(&m, 20000.0f);
    dmrMod_setPulsed(&m, true);
    std::mt19937 rng(5);
    std::vector<int16_t> out(N);
    for (int p = 0; p < 5; p++) {
        uint8_t bits[264];
        for (auto &b : bits)
            b = rng() & 1;
        dmrMod_period(&m, bits, out.data());
        /* Nothing of the previous period leaks into the first samples
         * beyond what its own symbols make: it begins at its first edge's
         * filter delay */
        CHECK(firstNonzero(out) >= 0);
        CHECK(firstNonzero(out) < 40);
        CHECK(lastNonzero(out) < 1400);
        int peak = 0;
        for (int n = 0; n < N; n++)
            peak = std::max(peak, std::abs((int)out[n]));
        CHECK(peak > 5000);
    }
}

TEST_CASE("Pulse statistics")
{
    struct dmrPulseStats s;
    dmrPulseStats_reset(&s);
    CHECK(s.switches == 0);

    dmrPulseStats_add(&s, 1, 20000, 10, 80);
    dmrPulseStats_add(&s, 0, 49000, 0, 90);
    dmrPulseStats_add(&s, 1, 19500, 250, 85);
    dmrPulseStats_add(&s, 0, 50100, 40, 70);
    dmrPulseStats_add(&s, 1, 21000, 100, 60);

    CHECK(s.switches == 5);
    CHECK(s.ons == 3);
    CHECK(s.offs == 2);
    CHECK(s.onMin == 19500);
    CHECK(s.onMax == 21000);
    CHECK(s.offMin == 49000);
    CHECK(s.offMax == 50100);
    CHECK(s.late == 1); /* only 250 us is past DMR_PULSE_LATE_US */
    CHECK(s.lateMax == 250);
    CHECK(s.durMax == 90);
}

TEST_CASE("A ramp is raised cosine, zero to full, rising")
{
    for (unsigned n : { 1u, 4u, 10u }) {
        CHECK(dmrPulse_rampLevel(0, n, 0xdf) == 0);
        CHECK(dmrPulse_rampLevel(n, n, 0xdf) == 0xdf);
        unsigned prev = 0;
        for (unsigned k = 1; k <= n; k++) {
            unsigned l = dmrPulse_rampLevel(k, n, 0xdf);
            CHECK(l >= prev);
            prev = l;
        }
    }
    /* Half way is half the level */
    CHECK(dmrPulse_rampLevel(2, 4, 200) == 100);
}

TEST_CASE("Without a ramp the events are the key on and off")
{
    struct dmrPulseTimes t;
    dmrPulse_times(&t, 0, 1000);
    struct dmrPulseEvent ev[DMR_PULSE_MAX_EVENTS];
    for (auto args : { std::pair<unsigned, unsigned>{ 0, 4 },
                       std::pair<unsigned, unsigned>{ 500, 0 } }) {
        unsigned n = dmrPulse_events(ev, &t, args.first, args.second, 1000,
                                     0xdf);
        REQUIRE(n == 2);
        CHECK(ev[0].kind == DMR_PULSE_PA_ON);
        CHECK(ev[0].us == t.onUs);
        CHECK(ev[1].kind == DMR_PULSE_PA_OFF);
        CHECK(ev[1].us == t.offUs);
    }
}

TEST_CASE("A ramp's events are in order and lie in the guards")
{
    const uint32_t guard = 1000, ramp = 500;
    const unsigned steps = 4;
    struct dmrPulseTimes t;
    dmrPulse_times(&t, 0, guard);
    /* The first and last symbol's edges, us */
    int32_t first = t.onUs + (int32_t)guard;
    int32_t last = t.offUs - (int32_t)guard;
    struct dmrPulseEvent ev[DMR_PULSE_MAX_EVENTS];
    unsigned n = dmrPulse_events(ev, &t, ramp, steps, guard, 0xdf);
    REQUIRE(n == 3 + 2 * steps);

    CHECK(ev[0].kind == DMR_PULSE_BIAS);
    CHECK(ev[0].level == 0);
    CHECK(ev[1].kind == DMR_PULSE_PA_ON);
    CHECK(ev[n - 1].kind == DMR_PULSE_PA_OFF);
    CHECK(ev[n - 1].us == t.offUs);
    for (unsigned i = 1; i < n; i++)
        CHECK(ev[i].us >= ev[i - 1].us);

    /* Up: ends at full by the first symbol; down: starts after the last */
    CHECK(ev[1 + steps].kind == DMR_PULSE_BIAS);
    CHECK(ev[1 + steps].level == 0xdf);
    CHECK(ev[1 + steps].us <= first);
    CHECK(ev[2 + steps].us > last);
    CHECK(ev[n - 2].level == 0);
    for (unsigned i = 2; i <= 1 + steps; i++)
        CHECK(ev[i].level >= ev[i - 1].level);
    for (unsigned i = 2 + steps; i < n - 1; i++)
        CHECK(ev[i].level <= ev[i - 1].level);

    /* A ramp longer than the guard is cut to it */
    unsigned m = dmrPulse_events(ev, &t, 5 * guard, steps, guard, 0xdf);
    CHECK(m == n);
    CHECK(ev[1 + steps].us == t.onUs + (int32_t)guard);
}
