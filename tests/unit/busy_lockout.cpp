/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Transmit > Busy lockout (core/busy_lockout.h).
 */

#include <catch2/catch_test_macros.hpp>
#include "core/busy_lockout.h"

TEST_CASE("Busy lockout refuses a press on a busy channel", "[busy]")
{
    struct busyLockout b = {};
    REQUIRE_FALSE(busyLockout_refuses(&b, true, false, false, true, 1000));
    REQUIRE(busyLockout_refuses(&b, true, true, false, true, 1030));
    // Held: refused also once the channel is clear
    REQUIRE(busyLockout_refuses(&b, true, true, false, true, 1060));
    REQUIRE(busyLockout_refuses(&b, true, true, false, false, 9000));
    // Let go and pressed again: transmits
    REQUIRE_FALSE(busyLockout_refuses(&b, true, false, false, false, 9030));
    REQUIRE_FALSE(busyLockout_refuses(&b, true, true, false, false, 9060));
}

TEST_CASE("Busy lockout is off unless set", "[busy]")
{
    struct busyLockout b = {};
    REQUIRE_FALSE(busyLockout_refuses(&b, false, true, false, true, 1000));
    // Turned on while PTT is held: not until the next press
    REQUIRE_FALSE(busyLockout_refuses(&b, true, true, false, true, 1030));
}

TEST_CASE("Busy lockout never cuts a transmission", "[busy]")
{
    struct busyLockout b = {};
    REQUIRE_FALSE(busyLockout_refuses(&b, true, true, false, false, 1000));
    // Busy before it is on air (the last reading), and while it is
    REQUIRE_FALSE(busyLockout_refuses(&b, true, true, false, true, 1030));
    for (long long t = 1060; t < 60000; t += 30)
        REQUIRE_FALSE(busyLockout_refuses(&b, true, true, true, true, t));
}

TEST_CASE("Our own transmission just over is not busy", "[busy]")
{
    struct busyLockout b = {};
    busyLockout_refuses(&b, true, true, false, false, 1000);
    busyLockout_refuses(&b, true, true, true, false, 2000);
    REQUIRE_FALSE(busyLockout_refuses(&b, true, false, false, true, 2030));
    // Pressed again at once
    REQUIRE_FALSE(busyLockout_refuses(&b, true, true, false, true, 2100));
    REQUIRE_FALSE(busyLockout_refuses(&b, true, false, false, true, 2130));
    // Later it counts
    REQUIRE(busyLockout_refuses(&b, true, true, false, true,
                                2000 + BUSY_LOCKOUT_GUARD_MS));
}
