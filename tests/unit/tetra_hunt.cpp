/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <map>
#include <vector>
#include "protocols/TETRA/TetraHunt.h"

/*
 * A simulated radio: TETRA carriers with a signal level, the 25 kHz filter
 * of the receiver (a carrier reads lower the further the tuned frequency is
 * from it), and the carriers that lock, after a delay, with their network.
 */
struct Carrier {
    uint32_t freq;
    int level;       // dBm at the carrier
    bool lockable;
    uint16_t mcc, mnc;
};

struct Sim {
    std::vector<Carrier> carriers;
    uint32_t tuned = 0;
    long long tunedAt = 0;
    long long now = 0;
    std::vector<uint32_t> tunes;
    unsigned probes = 0;
    uint32_t lowest = 0xffffffff, highest = 0;

    int level(uint32_t f) const
    {
        int best = -112 - (int)(f / 25000 % 3); // noise, a little uneven
        for (const Carrier &c : carriers) {
            int d = (int)((f > c.freq) ? f - c.freq : c.freq - f);
            if (d > 25000)
                continue;
            // -1 dB per 2.5 kHz off: a 25 kHz filter's skirt
            int v = c.level - d / 2500;
            if (v > best)
                best = v;
        }
        return best;
    }

    const Carrier *locked() const
    {
        for (const Carrier &c : carriers) {
            if (c.lockable && c.freq == tuned && now - tunedAt >= 1700)
                return &c;
        }
        return nullptr;
    }

    // Run to the end, 30 ms a step. Returns the tuned carrier at the end.
    void run(tetraHunt &h, long long maxMs = 600000)
    {
        for (long long end = now + maxMs; now < end; now += 30) {
            const Carrier *c = locked();
            tetraHuntStep s = tetraHunt_tick(&h, now, c != nullptr,
                                             c != nullptr, c ? c->mcc : 0,
                                             c ? c->mnc : 0, level(tuned));
            if (s.action == TETRA_HUNT_PROBE) {
                probes++;
                if (s.freq < lowest)
                    lowest = s.freq;
                if (s.freq > highest)
                    highest = s.freq;
                tetraHunt_probed(&h, s.freq, level(s.freq));
                now -= 29; // a probe takes ~1 ms of the 30
            } else if (s.action == TETRA_HUNT_TUNE) {
                tunes.push_back(s.freq);
                tuned = s.freq;
                tunedAt = now;
            } else if (s.action == TETRA_HUNT_DONE) {
                return;
            }
        }
        FAIL("the hunt did not end");
    }
};

static const uint32_t TORONTO = 422687500; // on 12.5 kHz above a 25 kHz mark

TEST_CASE("Hunt around a centre finds the carrier and stops at the lock")
{
    Sim sim;
    sim.carriers = { { TORONTO, -80, true, 302, 1 } };
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_AROUND, 423000000, TETRA_HUNT_SPAN_5, 0, 0);
    sim.run(h);
    REQUIRE(tetraHunt_found(&h) == TORONTO);
    REQUIRE(sim.tunes.size() == 1);
    REQUIRE(h.nNets == 1);
    REQUIRE(h.net[0].mcc == 302);
    // Only the span was swept: 10 MHz at 25 kHz, plus the refinement
    REQUIRE(sim.lowest >= 423000000 - TETRA_HUNT_SPAN_5 - 20000);
    REQUIRE(sim.highest <= 423000000 + TETRA_HUNT_SPAN_5 + 20000);
    REQUIRE(sim.probes < 500);
}

TEST_CASE("A carrier on the 25 kHz mark, between two grid points, is found")
{
    Sim sim;
    sim.carriers = { { 422700000, -85, true, 302, 1 } };
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_AROUND, 422000000, TETRA_HUNT_SPAN_5, 0, 0);
    sim.run(h);
    uint32_t f = tetraHunt_found(&h);
    REQUIRE(f != 0);
    uint32_t err = f > 422700000 ? f - 422700000 : 422700000 - f;
    REQUIRE(err <= TETRA_HUNT_RASTER_HZ);
    REQUIRE(f % TETRA_HUNT_RASTER_HZ == 0);
}

TEST_CASE("A carrier at the offset -6.25 kHz lands on the raster")
{
    Sim sim;
    sim.carriers = { { 421993750, -80, true, 302, 1 } };
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_AROUND, 422000000, TETRA_HUNT_SPAN_2, 0, 0);
    sim.run(h);
    // The nearest raster point locks in the simulation only at the exact
    // carrier: the hunt tuned there or one step off
    REQUIRE(!sim.tunes.empty());
    uint32_t t = sim.tunes[0];
    uint32_t err = t > 421993750 ? t - 421993750 : 421993750 - t;
    REQUIRE(err <= TETRA_HUNT_RASTER_HZ);
}

TEST_CASE("Nothing above the noise: no tune, nothing found")
{
    Sim sim;
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_AROUND, 422000000, TETRA_HUNT_SPAN_5, 0, 0);
    sim.run(h);
    REQUIRE(tetraHunt_found(&h) == 0);
    REQUIRE(sim.tunes.empty());
    REQUIRE(h.nNets == 0);
}

TEST_CASE("A signal below the floor is not tried")
{
    Sim sim;
    sim.carriers = { { TORONTO, -105, true, 302, 1 } };
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_AROUND, 423000000, TETRA_HUNT_SPAN_5, 0, 0);
    sim.run(h);
    REQUIRE(sim.tunes.empty());
}

TEST_CASE("A strong carrier that does not lock is given up after the time")
{
    Sim sim;
    sim.carriers = { { 421987500, -60, false, 0, 0 },
                     { TORONTO, -80, true, 302, 1 } };
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_AROUND, 422500000, TETRA_HUNT_SPAN_5, 0, 0);
    sim.run(h);
    REQUIRE(sim.tunes.size() == 2);
    REQUIRE(tetraHunt_found(&h) == TORONTO);
}

TEST_CASE("The network wanted: another network's cell is passed over")
{
    Sim sim;
    sim.carriers = { { 421987500, -60, true, 302, 7 },   // stronger, other
                     { TORONTO, -80, true, 302, 1 } };
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_AROUND, 422500000, TETRA_HUNT_SPAN_5, 302,
                    1);
    sim.run(h);
    REQUIRE(tetraHunt_found(&h) == TORONTO);
    REQUIRE(h.nNets == 2);
    // Listed strongest first
    REQUIRE(h.net[0].mnc == 7);
    REQUIRE(h.net[1].mnc == 1);
}

TEST_CASE("Any network: every one found is listed once, strongest first")
{
    Sim sim;
    sim.carriers = { { 391012500, -90, true, 204, 16 },
                     { 392012500, -70, true, 204, 16 }, // same network
                     { 421987500, -75, true, 302, 1 },
                     { 462012500, -88, true, 262, 9 } };
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_ANY, 0, 0, 0, 0);
    sim.run(h);
    REQUIRE(tetraHunt_found(&h) == 0);
    REQUIRE(h.nNets == 3);
    REQUIRE(h.net[0].mcc == 204);
    REQUIRE(h.net[0].rssi == -70);
    REQUIRE(h.net[0].freq == 392012500);
    REQUIRE(h.net[1].mcc == 302);
    REQUIRE(h.net[2].mcc == 262);
    // The three bands, and nothing outside them
    REQUIRE(sim.lowest >= 380000000 - 20000);
    REQUIRE(sim.highest <= 470000000 + 20000);
}

TEST_CASE("A centre outside the TETRA bands hunts all of them")
{
    Sim sim;
    sim.carriers = { { 452012500, -80, true, 310, 1 } };
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_AROUND, 146520000, TETRA_HUNT_SPAN_5, 0, 0);
    sim.run(h);
    REQUIRE(tetraHunt_found(&h) == 452012500);
    for (uint32_t t : sim.tunes)
        REQUIRE(tetraHunt_inBands(t));
}

TEST_CASE("A span that reaches into a gap between bands sweeps only the bands")
{
    Sim sim;
    tetraHunt h;
    // 405 to 415 MHz: only 410 to 415 is a TETRA band
    tetraHunt_start(&h, TETRA_HUNT_AROUND, 410000000, TETRA_HUNT_SPAN_5, 0, 0);
    sim.run(h);
    REQUIRE(sim.lowest >= 410000000 - 20000);
}

TEST_CASE("The progress runs from 0 to 100")
{
    Sim sim;
    sim.carriers = { { TORONTO, -80, true, 302, 1 } };
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_AROUND, 423000000, TETRA_HUNT_SPAN_5, 0, 0);
    REQUIRE(tetraHunt_active(&h));
    REQUIRE(tetraHunt_percent(&h) == 0);
    uint8_t last = 0;
    for (long long now = 0; now < 600000; now += 30) {
        const Carrier *c = sim.locked();
        sim.now = now;
        tetraHuntStep s = tetraHunt_tick(&h, now, c != nullptr, c != nullptr,
                                         c ? c->mcc : 0, c ? c->mnc : 0,
                                         sim.level(sim.tuned));
        uint8_t p = tetraHunt_percent(&h);
        REQUIRE(p >= last);
        last = p;
        if (s.action == TETRA_HUNT_PROBE)
            tetraHunt_probed(&h, s.freq, sim.level(s.freq));
        else if (s.action == TETRA_HUNT_TUNE) {
            sim.tuned = s.freq;
            sim.tunedAt = now;
        } else if (s.action == TETRA_HUNT_DONE)
            break;
    }
    REQUIRE(last == 100);
    REQUIRE(!tetraHunt_active(&h));
}

TEST_CASE("Stopped, the hunt asks for nothing")
{
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_ANY, 0, 0, 0, 0);
    tetraHunt_stop(&h);
    REQUIRE(!tetraHunt_active(&h));
    tetraHuntStep s = tetraHunt_tick(&h, 0, false, false, 0, 0, -100);
    REQUIRE(s.action == TETRA_HUNT_NONE);
}
