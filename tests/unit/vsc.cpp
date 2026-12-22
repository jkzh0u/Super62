/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Voice squelch (core/vsc.h) on synthetic audio at 8 kHz: speech-like
 * sound (a few harmonics of a pitch under a syllable envelope with pauses)
 * opens it; silence, a steady tone, CTCSS, a data burst and noise do not.
 * Real speech on a real receiver is only checked on air.
 */

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <vector>
#include "core/vsc.h"
#include "core/fm_privacy.h"

static const double PI = 3.14159265358979;

/* Run the detector over audio; return the fraction of 20 ms blocks it was
 * open in, from skip seconds on */
static double openFraction(const std::vector<int16_t> &audio, double skip)
{
    struct vsc v;
    vsc_init(&v);
    unsigned open = 0, total = 0;
    for (size_t i = 0; i + VSC_BLOCK <= audio.size(); i += VSC_BLOCK) {
        bool o = vsc_feed(&v, &audio[i], VSC_BLOCK);
        if (i >= (size_t)(skip * VSC_RATE)) {
            total++;
            open += o;
        }
    }
    return total ? (double)open / total : 0.0;
}

static std::vector<int16_t> speech(double seconds, double amp, double pitch)
{
    std::vector<int16_t> a((size_t)(seconds * VSC_RATE));
    uint32_t r = 12345;
    for (size_t n = 0; n < a.size(); n++) {
        double t = (double)n / VSC_RATE;
        /* Syllables at about 4 Hz, a pause every 6th: words */
        double syl = 0.5 + 0.5 * std::sin(2 * PI * 4.0 * t - 1.2);
        double word = (std::fmod(t, 1.5) < 1.1) ? 1.0 : 0.02;
        double env = syl * syl * word;
        /* Pitch glides a little; harmonics fall off */
        double ph = 2 * PI * (pitch * t + 8.0 * std::sin(2 * PI * 0.7 * t));
        double s = std::sin(ph) + 0.7 * std::sin(2 * ph) + 0.5 * std::sin(3 * ph)
                 + 0.3 * std::sin(5 * ph) + 0.2 * std::sin(9 * ph);
        r = r * 1664525u + 1013904223u;
        double nz = ((r >> 16) / 65536.0 - 0.5) * 0.05;
        a[n] = (int16_t)(amp * (env * s + nz));
    }
    return a;
}

static std::vector<int16_t> tone(double seconds, double amp, double hz)
{
    std::vector<int16_t> a((size_t)(seconds * VSC_RATE));
    for (size_t n = 0; n < a.size(); n++)
        a[n] = (int16_t)(amp * std::sin(2 * PI * hz * n / VSC_RATE));
    return a;
}

TEST_CASE("Speech opens the voice squelch")
{
    for (double pitch : { 100.0, 140.0, 220.0 }) {
        auto a = speech(6.0, 5000, pitch);
        /* Open in most of the blocks, once past the first window */
        REQUIRE(openFraction(a, 0.5) > 0.8);
    }
    /* A quiet voice too */
    REQUIRE(openFraction(speech(6.0, 1500, 130), 0.5) > 0.8);
}

TEST_CASE("Silence and a carrier keep it closed")
{
    std::vector<int16_t> a(8 * VSC_RATE, 0);
    REQUIRE(openFraction(a, 0) == 0.0);
    /* A DC offset only, the carrier's audio level */
    std::vector<int16_t> b(8 * VSC_RATE, 900);
    REQUIRE(openFraction(b, 0) == 0.0);
}

TEST_CASE("Steady tones keep it closed")
{
    REQUIRE(openFraction(tone(5, 6000, 1000), 0) == 0.0);
    REQUIRE(openFraction(tone(5, 6000, 1750), 0) == 0.0);
    REQUIRE(openFraction(tone(5, 3000, 300), 0) == 0.0);
    /* CTCSS 100 Hz leaking through */
    REQUIRE(openFraction(tone(5, 2500, 100), 0) == 0.0);
}

TEST_CASE("A data burst keeps it closed")
{
    /* 1200 baud AFSK, 1200 and 2200 Hz, bits from a fixed pattern */
    std::vector<int16_t> a(6 * VSC_RATE);
    double ph = 0;
    uint32_t r = 7;
    for (size_t n = 0; n < a.size(); n++) {
        if (n % (VSC_RATE / 1200) == 0)
            r = r * 1103515245u + 12345u;
        double f = (r >> 16) & 1 ? 1200.0 : 2200.0;
        ph += 2 * PI * f / VSC_RATE;
        a[n] = (int16_t)(6000 * std::sin(ph));
    }
    REQUIRE(openFraction(a, 0) == 0.0);
}

TEST_CASE("Noise keeps it closed")
{
    std::vector<int16_t> a(8 * VSC_RATE);
    uint32_t r = 99;
    for (auto &s : a) {
        r = r * 1664525u + 1013904223u;
        s = (int16_t)(((int)(r >> 16) - 32768) / 4);
    }
    REQUIRE(openFraction(a, 0) == 0.0);
}

TEST_CASE("It stays open for the hang time, then closes")
{
    auto a = speech(3.0, 5000, 130);
    struct vsc v;
    vsc_init(&v);
    for (size_t i = 0; i + VSC_BLOCK <= a.size(); i += VSC_BLOCK)
        vsc_feed(&v, &a[i], VSC_BLOCK);
    /* Speech has been heard lately; then plain silence */
    std::vector<int16_t> z(VSC_BLOCK, 0);
    bool wasOpen = vsc_isOpen(&v);
    unsigned closedAfter = 0;
    for (unsigned b = 0; b < 100 && vsc_isOpen(&v); b++) {
        vsc_feed(&v, z.data(), z.size());
        closedAfter++;
    }
    REQUIRE(wasOpen);
    REQUIRE(!vsc_isOpen(&v));
    /* Within the hang time and the window, not at once, not never */
    REQUIRE(closedAfter >= 2);
    REQUIRE(closedAfter <= VSC_HANG_BLOCKS + VSC_WINDOW);
}

TEST_CASE("The scrambler codes' frequencies")
{
    REQUIRE(fmScrambler_hz(0) == 0);
    REQUIRE(fmScrambler_hz(FM_SCRAMBLER_CODES + 1) == 0);
    unsigned last = 0;
    for (unsigned c = 1; c <= FM_SCRAMBLER_CODES; c++) {
        unsigned hz = fmScrambler_hz((uint8_t)c);
        REQUIRE(hz > last);
        REQUIRE(hz >= 2500);
        REQUIRE(hz <= 3500);
        last = hz;
    }
    REQUIRE(fmScrambler_hz(1) == 2560);
}
