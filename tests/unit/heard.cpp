/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <string>

extern "C" {
#include "core/heard.h"
}

static long long now;

/* A signal of a length in ms, then none */
static void signal(uint32_t hz, const char *name, rssi_t rssi, int ms)
{
    heard_update(0, true, hz, name, rssi, now);
    now += ms;
    heard_update(0, true, hz, name, rssi - 10, now);
    heard_update(0, false, hz, name, -127, now);
    now += 1000;
}

TEST_CASE("Stations heard last", "[heard]")
{
    REQUIRE(heard_get(0) == nullptr);

    signal(446000000, "", -80, 100); /* Too short */
    REQUIRE(heard_get(0) == nullptr);

    signal(446000000, "", -80, 1000);
    signal(462562500, "Repeater", -60, 1000);
    REQUIRE(heard_get(0)->hz == 462562500);
    REQUIRE(std::string(heard_get(0)->name) == "Repeater");
    REQUIRE(heard_get(0)->rssi == -60);
    REQUIRE(heard_get(0)->when == now - 1000);
    REQUIRE(heard_get(1)->hz == 446000000);
    REQUIRE(heard_get(2) == nullptr);

    /* Heard again: moved to the top, not twice in the list */
    signal(446000000, "", -70, 1000);
    REQUIRE(heard_get(0)->hz == 446000000);
    REQUIRE(heard_get(0)->rssi == -70);
    REQUIRE(heard_get(1)->hz == 462562500);
    REQUIRE(heard_get(2) == nullptr);

    /* Tuned away while receiving: two stations */
    heard_update(0, true, 145000000, "", -80, now);
    now += 1000;
    heard_update(0, true, 146000000, "", -80, now);
    REQUIRE(heard_get(0)->hz == 145000000);
    now += 1000;
    heard_update(0, false, 146000000, "", -127, now);
    REQUIRE(heard_get(0)->hz == 146000000);

    /* Full: the oldest go */
    for (uint32_t i = 0; i < HEARD_MAX; i++)
        signal(430000000 + i, "", -80, 1000);
    REQUIRE(heard_get(HEARD_MAX - 1)->hz == 430000000);
    REQUIRE(heard_get(HEARD_MAX) == nullptr);
}
