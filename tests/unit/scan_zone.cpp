/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The memory scan across modes (core/scan_zone.h).
 */

#include <catch2/catch_test_macros.hpp>
#include "core/scan_zone.h"

TEST_CASE("In a zone every mode is scanned but TETRA", "[scan_zone]")
{
    for (int all = 0; all < 2; all++) {
        for (uint8_t from : { OPMODE_FM, OPMODE_DMR, OPMODE_TETRA }) {
            for (uint8_t m : { OPMODE_FM, OPMODE_M17, OPMODE_DMR, OPMODE_NXDN,
                               OPMODE_P25, OPMODE_DSTAR, OPMODE_YSF,
                               OPMODE_DPMR })
                REQUIRE(scanZone_mode(m, true, all != 0, from));
            REQUIRE_FALSE(scanZone_mode(OPMODE_TETRA, true, all != 0, from));
            REQUIRE_FALSE(scanZone_mode(OPMODE_NONE, true, all != 0, from));
        }
    }
}

TEST_CASE("Without a zone the setting decides", "[scan_zone]")
{
    REQUIRE(scanZone_mode(OPMODE_DMR, false, false, OPMODE_DMR));
    REQUIRE_FALSE(scanZone_mode(OPMODE_P25, false, false, OPMODE_DMR));
    REQUIRE(scanZone_mode(OPMODE_P25, false, true, OPMODE_DMR));
    REQUIRE(scanZone_mode(OPMODE_FM, false, true, OPMODE_DMR));
    REQUIRE_FALSE(scanZone_mode(OPMODE_DSTAR, false, true, OPMODE_DMR));
    REQUIRE_FALSE(scanZone_mode(OPMODE_TETRA, false, true, OPMODE_DMR));
}

/* A zone of P25, DMR, DMR, NXDN, as places 0 to 3 */
static const uint32_t at[] = { 0, 1, 2, 3 };
static const uint8_t modes[] = { OPMODE_P25, OPMODE_DMR, OPMODE_DMR,
                                 OPMODE_NXDN };

TEST_CASE("The channel shown goes through all the zone", "[scan_zone]")
{
    // Between two mode changes, the DMR channels alone
    REQUIRE(scanZone_show(at, modes, 4, true, 1, OPMODE_DMR, false) == 2);
    REQUIRE(scanZone_show(at, modes, 4, true, 2, OPMODE_DMR, false) == 1);
    // The only one of its mode: it stays
    REQUIRE(scanZone_show(at, modes, 4, true, 3, OPMODE_NXDN, false) == -1);

    // Free to change the mode: each in turn, round at the end
    uint32_t on = 1;
    unsigned seen = 0;
    for (int i = 0; i < 4; i++) {
        int go = scanZone_show(at, modes, 4, true, on, modes[on], true);
        REQUIRE(go == (int)((on + 1) % 4));
        on = at[go];
        seen |= 1u << on;
    }
    REQUIRE(seen == 0xf);

    // Started from a channel not scanned (TETRA)
    REQUIRE(scanZone_show(at, modes, 4, true, 9, OPMODE_TETRA, true) == 0);
}

TEST_CASE("A part of a long zone: as far as the scan got", "[scan_zone]")
{
    REQUIRE(scanZone_show(at, modes, 4, false, 8, OPMODE_DMR, false) == 2);
    REQUIRE(scanZone_show(at, modes, 4, false, 8, OPMODE_DMR, true) == 3);
    REQUIRE(scanZone_show(at, modes, 4, false, 8, OPMODE_FM, false) == -1);
    REQUIRE(scanZone_show(at, modes, 4, false, 3, OPMODE_NXDN, true) == -1);
    REQUIRE(scanZone_show(at, modes, 0, true, 3, OPMODE_NXDN, true) == -1);
}

TEST_CASE("Channels that receive alike", "[scan_zone]")
{
    struct chlistChannel a = {};
    a.rxHz = 462700000;
    a.mode = OPMODE_DMR;
    a.name = "Clear";
    struct chlistChannel b = a;
    b.name = "Encrypted";
    REQUIRE(scanZone_sameSignal(&a, &b));
    b.rxTone = 2; // A colour code
    REQUIRE_FALSE(scanZone_sameSignal(&a, &b));
    b = a;
    b.mode = OPMODE_P25;
    REQUIRE_FALSE(scanZone_sameSignal(&a, &b));
    b = a;
    b.rxHz += 12500;
    REQUIRE_FALSE(scanZone_sameSignal(&a, &b));
    // FM: a tone, or the squelch, decides on each channel
    a.mode = b.mode = OPMODE_FM;
    b.rxHz = a.rxHz;
    REQUIRE_FALSE(scanZone_sameSignal(&a, &b));
}
