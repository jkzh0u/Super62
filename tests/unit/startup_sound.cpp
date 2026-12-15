/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdlib>
#include <vector>
#include "core/startup_sound.h"

static const size_t MS = STARTUP_SOUND_RATE / 1000;
static const double PI = 3.14159265358979323846;

/* Level of one frequency in a stretch of the sound, as a sine's amplitude */
static double level(const std::vector<int16_t> &s, size_t from, size_t to,
                    double hz)
{
    double re = 0, im = 0;
    for (size_t i = from; i < to; i++) {
        double w = 2 * PI * hz * i / STARTUP_SOUND_RATE;
        re += s[i] * std::cos(w);
        im += s[i] * std::sin(w);
    }
    return 2 * std::sqrt(re * re + im * im) / (to - from);
}

/* Root mean square of a stretch */
static double rms(const std::vector<int16_t> &s, size_t from, size_t to)
{
    double sum = 0;
    for (size_t i = from; i < to; i++)
        sum += (double)s[i] * s[i];
    return std::sqrt(sum / (to - from));
}

TEST_CASE("Startup sound: four rising notes", "[startup]")
{
    size_t n = startupSound_length(0);
    REQUIRE(n == (200 + 200 + 200 + 160) * MS);

    std::vector<int16_t> s(n + 10);
    REQUIRE(startupSound_render(0, s.data(), 0, s.size()) == n);

    // The strongest harmonic of each note is there, a neighbour's is not
    REQUIRE(level(s, 10 * MS, 190 * MS, 261) > 300);
    REQUIRE(level(s, 210 * MS, 390 * MS, 784) > 2000);
    REQUIRE(level(s, 210 * MS, 390 * MS, 660) < 100);
    REQUIRE(level(s, 410 * MS, 590 * MS, 660) > 4000);
    REQUIRE(level(s, 410 * MS, 590 * MS, 990) > 3000);
    REQUIRE(level(s, 610 * MS, 750 * MS, 2096) > 6000);
    REQUIRE(level(s, 610 * MS, 750 * MS, 784) < 100);

    // Louder note by note
    double a = rms(s, 10 * MS, 190 * MS);
    double b = rms(s, 210 * MS, 390 * MS);
    double c = rms(s, 410 * MS, 590 * MS);
    double d = rms(s, 610 * MS, 750 * MS);
    REQUIRE(a < b);
    REQUIRE(b < c);
    REQUIRE(c < d);

    // Starts and ends quietly, and never clips
    REQUIRE(s[0] == 0);
    REQUIRE(std::abs(s[n - 1]) < 1000);
    for (size_t i = 0; i < n; i++)
        REQUIRE(std::abs((int)s[i]) < 32000);
}

TEST_CASE("Startup sound renders the same in parts", "[startup]")
{
    size_t n = startupSound_length(0);
    std::vector<int16_t> whole(n), parts(n);
    startupSound_render(0, whole.data(), 0, n);
    for (size_t pos = 0; pos < n; pos += 240)
        startupSound_render(0, parts.data() + pos, pos, 240);
    REQUIRE(whole == parts);
    REQUIRE(startupSound_render(0, parts.data(), n, 10) == 0);
}

TEST_CASE("Every boot sound renders, Off is silent", "[startup]")
{
    for (uint8_t st = 0; st < STARTUP_SOUND_STYLES; st++) {
        size_t n = startupSound_length(st);
        REQUIRE(startupSound_name(st) != nullptr);
        if (st == STARTUP_SOUND_OFF) {
            REQUIRE(n == 0);
            continue;
        }
        REQUIRE(n > 0);
        std::vector<int16_t> s(n);
        REQUIRE(startupSound_render(st, s.data(), 0, n) == n);
    }
}
