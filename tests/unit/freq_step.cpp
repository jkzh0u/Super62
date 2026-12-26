/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Tuning steps, the air band's 8.33 kHz raster among them
 * (core/freq_step.h), and AM following the VFO (core/airband.h).
 */

#include <catch2/catch_test_macros.hpp>
#include <string.h>
#include "core/airband.h"
#include "core/freq_step.h"
#include "core/scan_watch.h"

static const uint32_t AIR = FREQ_STEP_8K33;

TEST_CASE("8.33 kHz steps land on the raster", "[step]")
{
    uint32_t f = 118000000;
    REQUIRE((f = freqStep_next(f, AIR, 1)) == 118008330);
    REQUIRE((f = freqStep_next(f, AIR, 1)) == 118016670);
    REQUIRE((f = freqStep_next(f, AIR, 1)) == 118025000);
    REQUIRE((f = freqStep_next(f, AIR, -1)) == 118016670);
    REQUIRE((f = freqStep_next(f, AIR, -1)) == 118008330);
    REQUIRE((f = freqStep_next(f, AIR, -1)) == 118000000);
    REQUIRE((f = freqStep_next(f, AIR, -1)) == 117991670);
}

TEST_CASE("8.33 kHz steps don't drift", "[step]")
{
    for (uint32_t start : { 118000000u, 118008330u, 118016670u, 18000000u }) {
        uint32_t f = start;
        for (int i = 1; i <= 69000; i++) {
            f = freqStep_next(f, AIR, 1);
            // Every third step is a whole 25 kHz further, exactly
            if (i % 3 == 0)
                REQUIRE(f == start + (uint32_t)(i / 3) * 25000u);
        }
        for (int i = 0; i < 69000; i++)
            f = freqStep_next(f, AIR, -1);
        REQUIRE(f == start);
    }
}

TEST_CASE("8.33 kHz steps from off the raster", "[step]")
{
    // 118.005 (as pilots say 118.000): the next line each way
    REQUIRE(freqStep_next(118005000, AIR, 1) == 118008330);
    REQUIRE(freqStep_next(118005000, AIR, -1) == 118000000);
    REQUIRE(freqStep_next(118012500, AIR, 1) == 118016670);
    REQUIRE(freqStep_next(118012500, AIR, -1) == 118008330);
    // Typed with 4 or 5 decimals, rounded or cut, or to the Hz: on it
    for (uint32_t f : { 118016600u, 118016660u, 118016667u, 118016670u }) {
        REQUIRE(freqStep_next(f, AIR, 1) == 118025000);
        REQUIRE(freqStep_next(f, AIR, -1) == 118008330);
    }
    REQUIRE(freqStep_next(0, AIR, -1) == 0);
}

TEST_CASE("Other steps add and take themselves", "[step]")
{
    REQUIRE(freqStep_next(460000000, 3125, 1) == 460003125);
    REQUIRE(freqStep_next(460003125, 3125, -1) == 460000000);
    REQUIRE(freqStep_next(146520000, 12500, -1) == 146507500);
    REQUIRE(freqStep_next(5000, 12500, -1) == 0);
}

TEST_CASE("The range scan keeps to the 8.33 kHz raster", "[step][scan]")
{
    const uint32_t lo = 118000000, hi = 118050000;
    uint32_t f = lo;
    const uint32_t up[] = { 118008330, 118016670, 118025000, 118033330,
                            118041670, 118050000, lo };
    for (uint32_t want : up)
        REQUIRE((f = scanRange_next(f, 1, AIR, lo, hi)) == want);
    REQUIRE(scanRange_next(lo, -1, AIR, lo, hi) == hi);
}

TEST_CASE("The VFO goes to AM into the air band and back out of it", "[am]")
{
    channel_t ch;
    memset(&ch, 0, sizeof(ch));
    ch.mode = OPMODE_FM;
    auto tune = [&](uint32_t hz) {
        uint32_t from = ch.rx_frequency;
        ch.rx_frequency = hz;
        airBand_follow(&ch, from);
        return ch.am == 1;
    };
    REQUIRE_FALSE(tune(146520000));
    REQUIRE(tune(118000000));
    REQUIRE(tune(136991670));
    REQUIRE_FALSE(tune(137000000));
    REQUIRE(tune(121500000));
    // FM picked there stays while tuning within it
    ch.am = 0;
    REQUIRE_FALSE(tune(121525000));
    REQUIRE_FALSE(tune(446000000));
    // AM picked elsewhere stays while tuning there
    ch.am = 1;
    REQUIRE(tune(446100000));
    // Other modes: not touched
    ch.mode = OPMODE_DMR;
    ch.am = 0;
    REQUIRE_FALSE(tune(121500000));
}

TEST_CASE("Dual-Watch's B is AM in the air band", "[am]")
{
    REQUIRE(airBand_watchAm(121500000, 446000000, false));
    REQUIRE_FALSE(airBand_watchAm(446000000, 121500000, true));
    REQUIRE_FALSE(airBand_watchAm(446000000, 146520000, false));
    REQUIRE(airBand_watchAm(145000000, 144300000, true));
}
