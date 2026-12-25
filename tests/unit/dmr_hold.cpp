/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <cstring>

extern "C" {
#include "protocols/DMR/DmrStatus.h"
}

static uint8_t zeros[264];

static bool call(uint8_t slot, uint8_t what, bool group, uint32_t dst)
{
    struct dmrEvent e;
    memset(&e, 0, sizeof(e));
    e.type = DMR_EV_CALL;
    e.u.call.what = (decltype(e.u.call.what))what;
    e.u.call.call.slot = slot;
    e.u.call.call.ids = true;
    e.u.call.call.group = group;
    e.u.call.call.dst = dst;
    e.u.call.call.src = 5;
    e.u.call.call.colourCode = 1;
    return dmrStatus_onEvent(&e, 1000);
}

static bool voice(uint8_t slot)
{
    struct dmrEvent e;
    memset(&e, 0, sizeof(e));
    e.type = DMR_EV_VOICE;
    e.u.voice.slot = slot;
    e.u.voice.colourCode = 1;
    e.u.voice.bits = zeros;
    e.u.voice.soft = zeros;
    return dmrStatus_onEvent(&e, 1060);
}

TEST_CASE("DMR talkgroup hold silences the other calls' voice", "[dmr]")
{
    dmrStatus_reset(1);
    dmrStatus_setFilter(DMR_SLOTS_BOTH, 0);
    dmrStatus_setHold(100);

    // Another talkgroup: hidden and silent; the one held: heard
    REQUIRE_FALSE(call(1, DMR_CALL_START, true, 200));
    REQUIRE_FALSE(voice(1));
    REQUIRE(call(2, DMR_CALL_START, true, 100));
    REQUIRE(voice(2));
    REQUIRE_FALSE(voice(1));

    // The next call on the timeslot is judged by itself
    call(1, DMR_CALL_END, true, 200);
    REQUIRE(call(1, DMR_CALL_START, true, 100));
    REQUIRE(voice(1));

    // A private call to the same number is not the talkgroup
    REQUIRE_FALSE(call(1, DMR_CALL_START, false, 100));
    REQUIRE_FALSE(voice(1));

    // The hold let go during the call: heard again
    dmrStatus_setHold(0);
    REQUIRE(voice(1));
}
