/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The frequencies the VFO scan found (core/scan_found.h).
 */

#include <catch2/catch_test_macros.hpp>
#include <string>
#include "core/scan_found.h"

TEST_CASE("Newest first, a frequency once for each mode", "[scan_found]")
{
    struct scanFound f = {};
    scanFound_stop(&f, 462700000, 2, 100);
    scanFound_stop(&f, 446006250, 2, 200);
    scanFound_stop(&f, 462700000, 1, 300);
    scanFound_stop(&f, 462700000, 2, 400);

    REQUIRE(f.n == 3);
    REQUIRE(f.e[0].hz == 462700000);
    REQUIRE(f.e[0].mode == 2);
    REQUIRE(f.e[0].times == 2);
    REQUIRE(f.e[0].when == 400);
    REQUIRE(f.e[1].mode == 1);
    REQUIRE(f.e[2].hz == 446006250);
}

TEST_CASE("A call named late is kept, a missing name loses nothing",
          "[scan_found]")
{
    struct scanFound f = {};
    scanFound_stop(&f, 462700000, 2, 100);
    scanFound_heard(&f, 462700000, 2, true, "", 150);
    REQUIRE(std::string(f.e[0].who).empty());
    scanFound_heard(&f, 462700000, 2, true, "TG 37270 from 37271", 200);
    scanFound_heard(&f, 462700000, 2, false, "no", 300);
    scanFound_heard(&f, 462700000, 2, true, NULL, 400);
    REQUIRE(std::string(f.e[0].who) == "TG 37270 from 37271");
    REQUIRE(f.e[0].when == 400);

    // Stopped there again: the name stays until there is another
    scanFound_stop(&f, 462700000, 2, 500);
    REQUIRE(std::string(f.e[0].who) == "TG 37270 from 37271");

    scanFound_heard(&f, 462700000, 2, true,
                    "a name much longer than the room there is for it", 600);
    REQUIRE(std::string(f.e[0].who).size() == SCAN_FOUND_WHO - 1);
}

TEST_CASE("Tuned elsewhere, the entry is left alone", "[scan_found]")
{
    struct scanFound f = {};
    scanFound_heard(&f, 1, 1, true, "x", 1); // Empty: nothing happens
    REQUIRE(f.n == 0);
    scanFound_stop(&f, 462700000, 2, 100);
    scanFound_heard(&f, 446000000, 2, true, "other", 200);
    REQUIRE_FALSE(f.live);
    // Back there without the scan: not the scan's find any more
    scanFound_heard(&f, 462700000, 2, true, "other", 300);
    REQUIRE(f.e[0].when == 100);
    REQUIRE(f.e[0].who[0] == '\0');
}

TEST_CASE("A full list loses its oldest", "[scan_found]")
{
    struct scanFound f = {};
    for (uint32_t i = 0; i < SCAN_FOUND_MAX + 3; i++)
        scanFound_stop(&f, 100000000 + i, 1, i);
    REQUIRE(f.n == SCAN_FOUND_MAX);
    REQUIRE(f.e[0].hz == 100000000 + SCAN_FOUND_MAX + 2);
    REQUIRE(f.e[SCAN_FOUND_MAX - 1].hz == 100000003);

    // The oldest found again goes to the top, none lost
    scanFound_stop(&f, 100000003, 1, 99);
    REQUIRE(f.n == SCAN_FOUND_MAX);
    REQUIRE(f.e[0].hz == 100000003);
    REQUIRE(f.e[1].hz == 100000000 + SCAN_FOUND_MAX + 2);
    REQUIRE(f.e[SCAN_FOUND_MAX - 1].hz == 100000004);
}
