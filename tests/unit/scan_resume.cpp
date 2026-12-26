/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <string.h>
#include "core/scan_resume.h"

TEST_CASE("Stored values keep their meaning", "[scan_resume]")
{
    REQUIRE(SCAN_RESUME_CARRIER == 0);
    REQUIRE(SCAN_RESUME_TIME == 1);
    REQUIRE(SCAN_RESUME_STOP == 2);
    REQUIRE(scanResume_quietMs(SCAN_RESUME_CARRIER) == 2000);
    REQUIRE(scanResume_quietMs(SCAN_RESUME_CARRIER_3S) == 3000);
    REQUIRE(scanResume_quietMs(SCAN_RESUME_CARRIER_5S) == 5000);
    REQUIRE(scanResume_quietMs(SCAN_RESUME_CARRIER_10S) == 10000);
}

TEST_CASE("Stepped through in the menu order", "[scan_resume]")
{
    const char *names[] = { "Carrier 2s",  "Carrier 3s", "Carrier 5s",
                            "Carrier 10s", "Time",       "Stop" };
    uint8_t v = SCAN_RESUME_CARRIER;
    for (int i = 0; i < SCAN_RESUME_NUM; i++) {
        REQUIRE(strcmp(scanResume_name(v), names[i]) == 0);
        REQUIRE(scanResume_step(scanResume_step(v, 1), -1) == v);
        v = scanResume_step(v, 1);
    }
    REQUIRE(v == SCAN_RESUME_CARRIER);
    REQUIRE(scanResume_step(v, -1) == SCAN_RESUME_STOP);
}

TEST_CASE("A value out of range is Carrier", "[scan_resume]")
{
    REQUIRE(scanResume_valid(200) == SCAN_RESUME_CARRIER);
    REQUIRE(scanResume_step(200, 1) == SCAN_RESUME_CARRIER_3S);
    REQUIRE(scanResume_quietMs(200) == 2000);
}
