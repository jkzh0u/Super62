/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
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
    std::vector<long long> tuneTimes;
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
                tuneTimes.push_back(now);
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
    // No lock: a raster step below and above, then the next carrier
    REQUIRE(sim.tunes.size() == 4);
    REQUIRE(sim.tunes[1] == sim.tunes[0] - TETRA_HUNT_RASTER_HZ);
    REQUIRE(sim.tunes[2] == sim.tunes[0] + TETRA_HUNT_RASTER_HZ);
    REQUIRE(sim.tunes[3] == TORONTO);
    REQUIRE(tetraHunt_found(&h) == TORONTO);
    // Given up at the lock times, not the whole try
    long long gap = sim.tuneTimes[1] - sim.tuneTimes[0];
    REQUIRE(gap >= TETRA_HUNT_LOCK_MS);
    REQUIRE(gap < TETRA_HUNT_LOCK_MS + 200);
    gap = sim.tuneTimes[2] - sim.tuneTimes[1];
    REQUIRE(gap >= TETRA_HUNT_ALT_LOCK_MS);
    REQUIRE(gap < TETRA_HUNT_ALT_LOCK_MS + 200);
}

TEST_CASE("Locked a raster step off: found on the main carrier it names")
{
    // It locks 6.25 kHz above the carrier (a weak lock that would not
    // hold); its broadcast names the main carrier
    Sim sim;
    sim.carriers = { { TORONTO + TETRA_HUNT_RASTER_HZ, -80, true, 302, 1 } };
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_AROUND, 423000000, TETRA_HUNT_SPAN_5, 0, 0);
    h.phase = TETRA_HUNT_TRY;
    h.nCand = 1;
    h.cand[0].freq = TORONTO + TETRA_HUNT_RASTER_HZ;
    h.cand[0].rssi = -80;
    h.trying = 0;
    h.alt = 0;
    h.tunePending = true;
    for (; sim.now < 60000; sim.now += 30) {
        const Carrier *c = sim.locked();
        if (c != nullptr)
            tetraHunt_mainCarrier(&h, TORONTO, 28);
        tetraHuntStep s = tetraHunt_tick(&h, sim.now, c != nullptr,
                                         c != nullptr, 302, 1, -80);
        if (s.action == TETRA_HUNT_TUNE) {
            sim.tuned = s.freq;
            sim.tunedAt = sim.now;
        } else if (s.action == TETRA_HUNT_DONE)
            break;
    }
    REQUIRE(tetraHunt_found(&h) == TORONTO);
    REQUIRE(h.nNets == 1);
    REQUIRE(h.net[0].freq == TORONTO);
    REQUIRE(h.net[0].la == 28);
}

TEST_CASE("A peak taken a raster step off still locks, a step aside")
{
    Sim sim;
    // The carrier locks only on its own frequency; the hunt's peak is
    // 6.25 kHz above it: start the try there by hand
    sim.carriers = { { TORONTO, -80, true, 302, 1 } };
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_AROUND, 423000000, TETRA_HUNT_SPAN_5, 0, 0);
    h.phase = TETRA_HUNT_TRY;
    h.nCand = 1;
    h.cand[0].freq = TORONTO + TETRA_HUNT_RASTER_HZ;
    h.cand[0].rssi = -80;
    h.trying = 0;
    h.alt = 0;
    h.tunePending = true;
    sim.run(h);
    REQUIRE(tetraHunt_found(&h) == TORONTO);
    REQUIRE(sim.tunes.size() == 2);
}

TEST_CASE("A cell heard right after the tune counts")
{
    Sim sim;
    sim.carriers = { { TORONTO, -80, true, 302, 1 } };
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_AROUND, 423000000, TETRA_HUNT_SPAN_5, 0, 0);
    // Lock and cell from the first tick after the settle time
    long long tunedAt = -1;
    for (long long now = 0; now < 600000; now += 30) {
        bool on = tunedAt >= 0 && sim.tuned == TORONTO
               && now - tunedAt >= TETRA_HUNT_SETTLE_MS;
        tetraHuntStep s = tetraHunt_tick(&h, now, on, on, 302, 1,
                                         sim.level(sim.tuned));
        if (s.action == TETRA_HUNT_PROBE)
            tetraHunt_probed(&h, s.freq, sim.level(s.freq));
        else if (s.action == TETRA_HUNT_TUNE) {
            sim.tuned = s.freq;
            tunedAt = now;
        } else if (s.action == TETRA_HUNT_DONE) {
            REQUIRE(now - tunedAt < 1000);
            break;
        }
    }
    REQUIRE(tetraHunt_found(&h) == TORONTO);
}

TEST_CASE("The progress moves while a carrier is tried")
{
    Sim sim;
    sim.carriers = { { 421987500, -60, false, 0, 0 } };
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_AROUND, 422500000, TETRA_HUNT_SPAN_5, 0, 0);
    uint8_t atTune = 0, later = 0;
    long long tunedAt = -1;
    for (long long now = 0; now < 600000; now += 30) {
        tetraHuntStep s = tetraHunt_tick(&h, now, false, false, 0, 0,
                                         sim.level(sim.tuned));
        if (s.action == TETRA_HUNT_PROBE)
            tetraHunt_probed(&h, s.freq, sim.level(s.freq));
        else if (s.action == TETRA_HUNT_TUNE) {
            sim.tuned = s.freq;
            if (tunedAt < 0) {
                tunedAt = now;
                atTune = tetraHunt_percent(&h);
            }
        } else if (s.action == TETRA_HUNT_DONE)
            break;
        if (tunedAt >= 0 && now - tunedAt == 3000)
            later = tetraHunt_percent(&h);
    }
    REQUIRE(later > atTune);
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

TEST_CASE("The network locked to at the start is listed without a try")
{
    Sim sim;
    sim.carriers = { { 462012500, -88, true, 262, 9 } };
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_ANY, 0, 0, 0, 0);
    tetraHunt_addNet(&h, 302, 2013, TORONTO, -83, 30);
    sim.run(h);
    REQUIRE(h.nNets == 2);
    REQUIRE(h.net[0].mcc == 302);   // the stronger, listed first
    REQUIRE(h.net[0].freq == TORONTO);
    REQUIRE(h.net[1].mcc == 262);
}

TEST_CASE("Two cells of one network are listed apart, by location area")
{
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_ANY, 0, 0, 0, 0);
    tetraHunt_addNet(&h, 302, 2013, 422687500, -89, 28);
    tetraHunt_addNet(&h, 302, 2013, 423487500, -83, 30);
    tetraHunt_addNet(&h, 302, 2013, 422687500, -80, 28); // stronger again
    REQUIRE(h.nNets == 2);
    REQUIRE(h.net[0].la == 28);
    REQUIRE(h.net[0].rssi == -80);
    REQUIRE(h.net[1].la == 30);
}

TEST_CASE("Peaks that did not lock are remembered, and passed over")
{
    // A strong carrier that never locks, and a weaker TETRA one
    Sim sim;
    sim.carriers = { { 421087500, -67, false, 0, 0 },
                     { TORONTO, -88, true, 302, 1 } };
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_ANY, 0, 0, 0, 0);
    sim.run(h);
    REQUIRE(h.nFailed >= 1);
    bool dead = false;
    for (unsigned i = 0; i < h.nFailed; i++)
        dead = dead || (h.failed[i] > 421087500 - 20000
                        && h.failed[i] < 421087500 + 20000);
    REQUIRE(dead);

    // The next hunt passes over it: never tuned there
    uint32_t skip[TETRA_HUNT_MAX_CANDIDATES];
    unsigned n = h.nFailed;
    for (unsigned i = 0; i < n; i++)
        skip[i] = h.failed[i];
    Sim again;
    again.carriers = sim.carriers;
    tetraHunt h2;
    tetraHunt_start(&h2, TETRA_HUNT_ANY, 0, 0, 0, 0);
    tetraHunt_skip(&h2, skip, n);
    again.run(h2);
    for (uint32_t t : again.tunes) {
        REQUIRE((t < 421087500 - 25000 || t > 421087500 + 25000));
    }
    REQUIRE(h2.nNets == 1);
}

TEST_CASE("All the bands keep more peaks than a hunt around a frequency")
{
    // 16 strong carriers that never lock, and TTC weaker than all of them
    Sim sim;
    for (unsigned i = 0; i < 16; i++)
        sim.carriers.push_back({ 410012500u + i * 500000u, -70, false, 0, 0 });
    sim.carriers.push_back({ TORONTO, -88, true, 302, 1 });
    tetraHunt h;
    tetraHunt_start(&h, TETRA_HUNT_ANY, 0, 0, 0, 0);
    sim.run(h, 2000000);
    REQUIRE(h.nNets == 1);
    REQUIRE(h.net[0].mcc == 302);
}

// Runs a range hunt, checking that nothing outside lo..hi is measured or
// tuned, and that the percentage never falls
static void runRange(Sim &sim, tetraHunt &h, uint32_t lo, uint32_t hi)
{
    uint8_t last = 0;
    for (long long end = sim.now + 3600000; sim.now < end; sim.now += 30) {
        const Carrier *c = sim.locked();
        tetraHuntStep s = tetraHunt_tick(&h, sim.now, c != nullptr,
                                         c != nullptr, c ? c->mcc : 0,
                                         c ? c->mnc : 0,
                                         sim.level(sim.tuned));
        uint8_t p = tetraHunt_percent(&h);
        if (p < last || p > 100)
            FAIL("percent " << (int)last << " to " << (int)p);
        last = p;
        if (s.action == TETRA_HUNT_DONE) {
            REQUIRE(p == 100);
            return;
        }
        if (s.action == TETRA_HUNT_NONE)
            continue;
        if (s.freq < lo || s.freq > hi)
            FAIL("outside the range: " << s.freq);
        if (s.action == TETRA_HUNT_PROBE) {
            sim.probes++;
            sim.lowest = std::min(sim.lowest, s.freq);
            sim.highest = std::max(sim.highest, s.freq);
            tetraHunt_probed(&h, s.freq, sim.level(s.freq));
            sim.now -= 29;
        } else {
            sim.tunes.push_back(s.freq);
            sim.tuned = s.freq;
            sim.tunedAt = sim.now;
        }
    }
    FAIL("the hunt did not end");
}

TEST_CASE("Range: measured exactly from one limit to the other")
{
    Sim sim;
    sim.carriers = { { TORONTO, -80, true, 302, 1 },
                     { 411987500, -50, true, 302, 7 },   // just below it
                     { 424012500, -50, true, 302, 8 } }; // just above
    tetraHunt h;
    tetraHunt_startRange(&h, 412000000, 424000000);
    REQUIRE(tetraHunt_active(&h));
    runRange(sim, h, 412000000, 424000000);
    REQUIRE(sim.lowest == 412000000);
    REQUIRE(sim.highest == 424000000);
    REQUIRE(tetraHunt_found(&h) == 0);
    REQUIRE(h.nNets == 1);
    REQUIRE(h.net[0].freq == TORONTO);
}

TEST_CASE("Range: every network in it is listed, not the first alone")
{
    Sim sim;
    sim.carriers = { { 413012500, -70, true, 302, 7 },
                     { TORONTO, -80, true, 302, 1 },
                     { 452012500, -60, true, 310, 1 } }; // not in the range
    tetraHunt h;
    tetraHunt_startRange(&h, 412000000, 424000000);
    runRange(sim, h, 412000000, 424000000);
    REQUIRE(h.nNets == 2);
    REQUIRE(h.net[0].mnc == 7);
    REQUIRE(h.net[1].mnc == 1);
}

TEST_CASE("Range: a carrier on either limit is found")
{
    for (uint32_t at : { 422000000u, 423000000u, 422006250u, 422993750u }) {
        Sim sim;
        sim.carriers = { { at, -80, true, 302, 1 } };
        tetraHunt h;
        tetraHunt_startRange(&h, 422000000, 423000000);
        runRange(sim, h, 422000000, 423000000);
        CAPTURE(at);
        REQUIRE(h.nNets == 1);
        REQUIRE(h.net[0].freq == at);
    }
}

TEST_CASE("Range: the narrowest finds its carrier")
{
    Sim sim;
    sim.carriers = { { TORONTO, -85, true, 302, 1 } };
    uint32_t lo, hi;
    REQUIRE(tetraHunt_range(422637500, 422737500, 0, TETRA_HUNT_SPAN_5, &lo,
                            &hi));
    tetraHunt h;
    tetraHunt_startRange(&h, lo, hi);
    REQUIRE(h.points == 5);
    runRange(sim, h, 422637500, 422737500);
    REQUIRE(h.nNets == 1);
    REQUIRE(h.net[0].freq == TORONTO);
}

TEST_CASE("Range: all the receiver tunes, full of carriers")
{
    Sim sim;
    // More carriers than places, none TETRA but the two strongest
    for (uint32_t i = 0; i < 200; i++)
        sim.carriers.push_back({ 20012500 + i * 2500000, -90 + (int)(i % 7),
                                 false, 0, 0 });
    sim.carriers.push_back({ 151012500, -60, true, 302, 1 });
    sim.carriers.push_back({ 555012500, -62, true, 302, 2 });
    tetraHunt h;
    tetraHunt_startRange(&h, TETRA_HUNT_RX_MIN_HZ, TETRA_HUNT_RX_MAX_HZ);
    runRange(sim, h, TETRA_HUNT_RX_MIN_HZ, TETRA_HUNT_RX_MAX_HZ);
    REQUIRE(sim.lowest == TETRA_HUNT_RX_MIN_HZ);
    REQUIRE(sim.highest == TETRA_HUNT_RX_MAX_HZ);
    REQUIRE(h.points == h.pointsDone);
    REQUIRE(h.nCand <= TETRA_HUNT_MAX_CANDIDATES);
    REQUIRE(h.nNets == 2);
}

TEST_CASE("Range: progress counts every point, whatever the limits")
{
    const uint32_t r[][2] = { { 412000000, 412100000 },
                              { 412012500, 412112500 },
                              { 412006250, 413000000 },
                              { 412012500, 412987500 },
                              { 400000000, 410000000 } };
    for (auto &x : r) {
        Sim sim;
        tetraHunt h;
        tetraHunt_startRange(&h, x[0], x[1]);
        runRange(sim, h, x[0], x[1]);
        CAPTURE(x[0], x[1]);
        REQUIRE(h.points == h.pointsDone);
        REQUIRE(sim.probes == h.points);
        REQUIRE(sim.lowest == x[0]);
        REQUIRE(sim.highest == x[1]);
    }
}

TEST_CASE("Range: outside the TETRA bands it hunts just what was typed")
{
    Sim sim;
    sim.carriers = { { 146012500, -80, true, 302, 1 },
                     { TORONTO, -60, true, 302, 2 } };
    REQUIRE(!tetraHunt_inBands(146012500));
    tetraHunt h;
    tetraHunt_startRange(&h, 144000000, 148000000);
    runRange(sim, h, 144000000, 148000000);
    REQUIRE(h.nNets == 1);
    REQUIRE(h.net[0].freq == 146012500);
}

TEST_CASE("Range: limits off the raster are rounded inwards, cut and swapped")
{
    tetraHunt h;
    tetraHunt_startRange(&h, 424000100, 412003300);
    REQUIRE(h.lo[0] == 412006250);
    REQUIRE(h.hi[0] == 424000000);
    tetraHunt_startRange(&h, 1000000, 900000000);
    REQUIRE(h.lo[0] == TETRA_HUNT_RX_MIN_HZ);
    REQUIRE(h.hi[0] == TETRA_HUNT_RX_MAX_HZ);
    // Nothing the receiver tunes: over at once
    tetraHunt_startRange(&h, 700000000, 800000000);
    REQUIRE(!tetraHunt_active(&h));
    REQUIRE(tetraHunt_tick(&h, 0, false, false, 0, 0, -100).action
            == TETRA_HUNT_DONE);
}

TEST_CASE("The range of the limits typed")
{
    uint32_t lo = 0, hi = 0;
    const uint32_t span = TETRA_HUNT_SPAN_5;

    // Both, in either order
    REQUIRE(tetraHunt_range(412000000, 424000000, TORONTO, span, &lo, &hi));
    REQUIRE(lo == 412000000);
    REQUIRE(hi == 424000000);
    REQUIRE(tetraHunt_range(424000000, 412000000, TORONTO, span, &lo, &hi));
    REQUIRE(lo == 412000000);
    REQUIRE(hi == 424000000);
    // One: twice the span from it
    REQUIRE(tetraHunt_range(412000000, 0, TORONTO, span, &lo, &hi));
    REQUIRE(lo == 412000000);
    REQUIRE(hi == 422000000);
    REQUIRE(tetraHunt_range(0, 424000000, TORONTO, span, &lo, &hi));
    REQUIRE(lo == 414000000);
    REQUIRE(hi == 424000000);
    // None: around the frequency, in its band
    REQUIRE(tetraHunt_range(0, 0, TORONTO, span, &lo, &hi));
    REQUIRE(lo == TORONTO - span);
    REQUIRE(hi == TORONTO + span);
    REQUIRE(tetraHunt_range(0, 0, 412000000, span, &lo, &hi));
    REQUIRE(lo == 410000000);
    REQUIRE(hi == 417000000);
    REQUIRE(tetraHunt_range(0, 0, 146000000, span, &lo, &hi));
    REQUIRE(lo == 141000000);
    REQUIRE(hi == 151000000);
    // Too narrow, and past what the receiver tunes
    REQUIRE(!tetraHunt_range(412000000, 412000000, TORONTO, span, &lo, &hi));
    REQUIRE(!tetraHunt_range(412000000, 412099900, TORONTO, span, &lo, &hi));
    REQUIRE(tetraHunt_range(412000000, 412100000, TORONTO, span, &lo, &hi));
    REQUIRE(!tetraHunt_range(650000000, 660000000, TORONTO, span, &lo, &hi));
    REQUIRE(tetraHunt_range(590000000, 660000000, TORONTO, span, &lo, &hi));
    REQUIRE(hi == TETRA_HUNT_RX_MAX_HZ);
}

TEST_CASE("How long a hunt takes")
{
    unsigned least = 0, most = 0;
    // All the bands: 33 s of measurements on the radio, 20 peaks at most
    tetraHunt_estimate(TETRA_HUNT_BANDS_HZ, &least, &most);
    REQUIRE(least >= 32);
    REQUIRE(least <= 35);
    REQUIRE(most > least + 120);
    REQUIRE(most < 200);
    // A narrow range has room for few peaks
    tetraHunt_estimate(TETRA_HUNT_MIN_RANGE_HZ, &least, &most);
    REQUIRE(least == 1);
    REQUIRE(most <= 21);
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

static tetraHuntSeen seenCell(uint16_t mcc, uint16_t mnc, uint16_t la,
                              uint32_t freq, long long when)
{
    tetraHuntSeen s = {};
    s.when = when;
    s.freq = freq;
    s.mcc = mcc;
    s.mnc = mnc;
    s.la = la;
    s.rssi = -90;
    return s;
}

TEST_CASE("Hunt history: newest first, a cell found again moves up")
{
    tetraHuntHistory h = {};
    tetraHuntSeen a = seenCell(302, 2013, 28, 422687500u, 1000);
    tetraHuntSeen b = seenCell(302, 2013, 30, 423487500u, 2000);
    tetraHuntSeen c = seenCell(204, 16, 4, 391012500u, 3000);
    tetraHunt_historyAdd(&h, &a);
    tetraHunt_historyAdd(&h, &b);
    tetraHunt_historyAdd(&h, &c);
    REQUIRE(h.n == 3);
    REQUIRE(h.e[0].mcc == 204);
    REQUIRE(h.e[1].la == 30);
    REQUIRE(h.e[2].la == 28);

    /* LA 28 again, later and stronger: first, once */
    tetraHuntSeen a2 = seenCell(302, 2013, 28, 422687500u, 4000);
    a2.rssi = -80;
    tetraHunt_historyAdd(&h, &a2);
    REQUIRE(h.n == 3);
    REQUIRE(h.e[0].la == 28);
    REQUIRE(h.e[0].when == 4000);
    REQUIRE(h.e[0].rssi == -80);
    REQUIRE(h.e[1].mcc == 204);
    REQUIRE(h.e[2].la == 30);

    /* Same network and LA on another frequency: a cell of its own */
    tetraHuntSeen a3 = seenCell(302, 2013, 28, 422462500u, 5000);
    tetraHunt_historyAdd(&h, &a3);
    REQUIRE(h.n == 4);
    REQUIRE(h.e[0].freq == 422462500u);
    REQUIRE(h.e[1].freq == 422687500u);
}

TEST_CASE("Hunt history: full, the oldest goes")
{
    tetraHuntHistory h = {};
    for (unsigned i = 0; i < TETRA_HUNT_HISTORY + 3; i++) {
        tetraHuntSeen s = seenCell(302, 1, (uint16_t)(i + 1),
                                   410000000u + i * 25000u, i);
        tetraHunt_historyAdd(&h, &s);
    }
    REQUIRE(h.n == TETRA_HUNT_HISTORY);
    REQUIRE(h.e[0].la == TETRA_HUNT_HISTORY + 3);
    REQUIRE(h.e[TETRA_HUNT_HISTORY - 1].la == 4);

    /* The last one found again: no place lost, it goes first */
    tetraHuntSeen s = seenCell(302, 1, 4, 410000000u + 3 * 25000u, 99);
    tetraHunt_historyAdd(&h, &s);
    REQUIRE(h.n == TETRA_HUNT_HISTORY);
    REQUIRE(h.e[0].la == 4);
    REQUIRE(h.e[TETRA_HUNT_HISTORY - 1].la == 5);
}

TEST_CASE("Country of a mobile country code")
{
    REQUIRE(std::string(tetraHunt_country(302)) == "Canada");
    REQUIRE(std::string(tetraHunt_country(234)) == "UK");
    REQUIRE(std::string(tetraHunt_country(235)) == "UK");
    REQUIRE(std::string(tetraHunt_country(310)) == "USA");
    REQUIRE(std::string(tetraHunt_country(316)) == "USA");
    REQUIRE(std::string(tetraHunt_country(405)) == "India");
    REQUIRE(std::string(tetraHunt_country(204)) == "Netherlands");
    REQUIRE(std::string(tetraHunt_country(262)) == "Germany");
    REQUIRE(std::string(tetraHunt_country(724)) == "Brazil");
    REQUIRE(tetraHunt_country(317) == nullptr);
    REQUIRE(tetraHunt_country(0) == nullptr);
    REQUIRE(tetraHunt_country(999) == nullptr);
    REQUIRE(tetraHunt_country(1023) == nullptr);
}

TEST_CASE("Cell text: country, network and location area, each hideable")
{
    char buf[48];
    auto text = [&](uint16_t mcc, uint16_t mnc, uint16_t la, uint8_t hide) {
        tetraHunt_cellText(mcc, mnc, la, hide, buf, sizeof(buf));
        return std::string(buf);
    };

    REQUIRE(text(302, 2013, 30, 0) == "Canada 2013 LA 30");

    /* The network as its code alone: no country, known or not */
    REQUIRE(text(302, 2013, 30, TETRA_CELL_NET_MNC) == "2013 LA 30");
    REQUIRE(text(302, 2013, 30, TETRA_CELL_NET_MNC | TETRA_CELL_HIDE_LA)
            == "2013");
    REQUIRE(text(999, 5, 3, TETRA_CELL_NET_MNC) == "5 LA 3");
    REQUIRE(text(302, 2013, 30, TETRA_CELL_NET_MNC | TETRA_CELL_HIDE_COUNTRY)
            == "2013 LA 30");
    /* Hidden network wins over MNC only */
    REQUIRE(text(302, 2013, 30, TETRA_CELL_NET_MNC | TETRA_CELL_HIDE_NET)
            == "Canada LA 30");
    REQUIRE(text(302, 2013, 30, TETRA_CELL_HIDE_COUNTRY) == "302-2013 LA 30");
    REQUIRE(text(302, 2013, 30, TETRA_CELL_HIDE_NET) == "Canada LA 30");
    REQUIRE(text(302, 2013, 30, TETRA_CELL_HIDE_LA) == "Canada 2013");
    REQUIRE(text(302, 2013, 30, TETRA_CELL_HIDE_COUNTRY | TETRA_CELL_HIDE_NET)
            == "LA 30");
    REQUIRE(text(302, 2013, 30, TETRA_CELL_HIDE_COUNTRY | TETRA_CELL_HIDE_LA)
            == "302-2013");
    REQUIRE(text(302, 2013, 30, TETRA_CELL_HIDE_NET | TETRA_CELL_HIDE_LA)
            == "Canada");
    REQUIRE(text(999, 5, 3, 0) == "999-5 LA 3");
    REQUIRE(text(999, 5, 3, TETRA_CELL_HIDE_NET) == "LA 3");
    REQUIRE(text(999, 5, 3, TETRA_CELL_HIDE_LA) == "999-5");

    /* All hidden would leave nothing: the location area stays */
    REQUIRE(text(302, 2013, 30, TETRA_CELL_HIDE_ALL) == "LA 30");

    /* A buffer too small: cut, but always terminated */
    for (size_t len = 1; len < 18; len++) {
        char small[24];
        memset(small, 'x', sizeof(small));
        tetraHunt_cellText(302, 2013, 30, 0, small, len);
        REQUIRE(strlen(small) == std::min<size_t>(len - 1, 17));
        REQUIRE(std::string("Canada 2013 LA 30").compare(0, strlen(small),
                                                         small) == 0);
    }
    tetraHunt_cellText(302, 2013, 30, 0, nullptr, 0);
}

TEST_CASE("Country of a mobile country code, short for a small space")
{
    REQUIRE(std::string(tetraHunt_countryShort(302)) == "Canada");
    REQUIRE(std::string(tetraHunt_countryShort(234)) == "UK");
    REQUIRE(std::string(tetraHunt_countryShort(262)) == "Germany");
    REQUIRE(std::string(tetraHunt_countryShort(204)) == "NETH");
    REQUIRE(std::string(tetraHunt_countryShort(228)) == "SWIZ");
    REQUIRE(std::string(tetraHunt_countryShort(515)) == "PHIL");
    REQUIRE(tetraHunt_countryShort(999) == nullptr);

    /* Every country in the table fits: its name, or four letters */
    unsigned longNames = 0;
    for (uint16_t mcc = 200; mcc < 750; mcc++) {
        const char *full = tetraHunt_country(mcc);
        const char *shortName = tetraHunt_countryShort(mcc);
        if (full == nullptr) {
            REQUIRE(shortName == nullptr);
            continue;
        }
        if (std::string(full).size() <= TETRA_COUNTRY_SHORT_MAX) {
            REQUIRE(std::string(shortName) == full);
        } else {
            longNames++;
            REQUIRE(std::string(shortName).size() == 4);
        }
    }
    REQUIRE(longNames > 15);
}
