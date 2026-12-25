/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The TETRA demodulator on audio that is no signal: flat (muted) samples
 * used to give it an infinite gain, and the first signal then hung it.
 */

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdlib>
#include <random>
#include <unistd.h>
#include <vector>
#include "protocols/TETRA/TetraBurst.h"
#include "protocols/TETRA/TetraDemod.h"

namespace
{

constexpr size_t BLOCK = 480; /* 10 ms */
/* Seconds a test may take: SIGALRM ends one that hangs */
constexpr unsigned HANG_LIMIT = 60;

struct TimeLimit {
    TimeLimit()
    {
        alarm(HANG_LIMIT);
    }
    ~TimeLimit()
    {
        alarm(0);
    }
};

struct Demod {
    struct tetraDemod dm;
    std::vector<int8_t> soft = std::vector<int8_t>(4 * BLOCK);

    Demod()
    {
        tetraDemod_init(&dm);
    }

    void run(const std::vector<int16_t> &in)
    {
        for (size_t i = 0; i + BLOCK <= in.size(); i += BLOCK) {
            size_t n = tetraDemod_process(&dm, &in[i], BLOCK, soft.data());
            REQUIRE(n <= soft.size());
            REQUIRE(std::isfinite(dm.gain));
            REQUIRE(std::isfinite(dm.offset));
            REQUIRE(std::isfinite(dm.errPow));
        }
    }
};

/*
 * A discriminator's output for random pi/4-DQPSK symbols: the frequency held
 * over each symbol, at 48 kHz (8 / 3 samples a symbol), averaged per sample.
 */
std::vector<int16_t> signal(float seconds, float level, unsigned seed)
{
    std::mt19937 rng(seed);
    std::vector<int16_t> out((size_t)(seconds * 48000));
    std::vector<int> syms(out.size() * 3 / 8 + 2);
    for (int &s : syms)
        s = 2 * (int)(rng() % 4) - 3;
    for (size_t i = 0; i < out.size(); i++) {
        float acc = 0;
        for (size_t k = 0; k < 24; k++)
            acc += (float)syms[(24 * i + k) * 3 / (8 * 24)];
        out[i] = (int16_t)std::lround(level / 3 * acc / 24);
    }
    return out;
}

std::vector<int16_t> noise(float seconds, int peak, unsigned seed)
{
    std::mt19937 rng(seed);
    std::vector<int16_t> out((size_t)(seconds * 48000));
    for (int16_t &v : out)
        v = (int16_t)((int)(rng() % (2 * peak + 1)) - peak);
    return out;
}

std::vector<int16_t> flat(float seconds, int16_t value)
{
    return std::vector<int16_t>((size_t)(seconds * 48000), value);
}

/* The gain a signal of this level needs: pi/4 for a third of it, summed */
float idealGain(float level)
{
    return 3 * 0.785398f / (8 * level);
}

} // namespace

TEST_CASE("TETRA demodulator: signal after flat audio", "[tetra][demod]")
{
    TimeLimit limit;
    for (int16_t dc : { 0, 1, -300, 32767 }) {
        INFO("flat at " << dc);
        Demod d;
        d.run(flat(1.0f, dc));
        d.run(noise(5.0f, 4000, 2));
        d.run(flat(2.0f, dc));
        d.run(noise(5.0f, 32767, 3));
    }
}

TEST_CASE("TETRA demodulator: locks after flat audio, at any level",
          "[tetra][demod]")
{
    TimeLimit limit;
    for (float level : { 30.0f, 300.0f, 3000.0f, 30000.0f }) {
        INFO("level " << level);
        Demod d;
        d.run(flat(1.0f, 0));
        d.run(signal(3.0f, level, 4));
        CHECK(tetraDemod_phaseError(&d.dm) < 25);
        CHECK(std::fabs(d.dm.gain / idealGain(level) - 1) < 0.35f);
        /* Muted while locked, then the signal again */
        d.run(flat(2.0f, 0));
        d.run(signal(8.0f, level, 5));
        CHECK(tetraDemod_phaseError(&d.dm) < 25);
        CHECK(std::fabs(d.dm.gain / idealGain(level) - 1) < 0.35f);
    }
}

TEST_CASE("TETRA demodulator: muted at any moment of the acquisition",
          "[tetra][demod]")
{
    TimeLimit limit;
    for (int ms = 10; ms <= 700; ms += 30) {
        INFO("signal for " << ms << " ms, then flat");
        Demod d;
        d.run(signal((float)ms / 1000, 3000.0f, 6));
        d.run(flat(1.5f, 0));
        d.run(signal(8.0f, 3000.0f, 7));
        CHECK(tetraDemod_phaseError(&d.dm) < 25);
    }
}

TEST_CASE("TETRA burst demodulator: ends with an absurd equalizer",
          "[tetra][demod]")
{
    TimeLimit limit;
    static struct tetraBurst b;
    std::vector<int8_t> soft(16384);
    for (float tap : { 1e12f, INFINITY, NAN }) {
        INFO("tap " << tap);
        float eq[TETRA_BURST_EQ_TAPS] = {};
        eq[TETRA_BURST_EQ_TAPS / 2] = tap;
        tetraBurst_init(&b, 1e-4f, eq);
        auto in = signal(2.0f, 3000.0f, 8);
        for (size_t i = 0; i + BLOCK <= in.size(); i += BLOCK)
            REQUIRE(tetraBurst_process(&b, &in[i], BLOCK, soft.data())
                    <= soft.size());
    }
}
