/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Fast copy in a digital mode: what it reads from the status on the
 * frequency found, filtered calls included, and what green keeps.
 */

#define CONFIG_DMR_RX
#define CONFIG_NXDN_RX
#define CONFIG_P25_RX

#include <cstring>
#include <catch2/catch_test_macros.hpp>
#include "core/fast_copy_ids.h"

static const uint32_t HZ = 446081250;

static void dmrCall(uint8_t cc, uint32_t dst, uint32_t src, bool group)
{
    struct dmrEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = DMR_EV_CALL;
    ev.u.call.what = DMR_CALL_START;
    ev.u.call.call.slot = 1;
    ev.u.call.call.colourCode = cc;
    ev.u.call.call.ids = true;
    ev.u.call.call.group = group;
    ev.u.call.call.dst = dst;
    ev.u.call.call.src = src;
    dmrStatus_onEvent(&ev, 1000);
}

static void nxdnCall(uint8_t ran, uint16_t dst, uint16_t src)
{
    struct nxdnEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = NXDN_EV_CALL;
    ev.u.call.what = NXDN_CALL_START;
    ev.u.call.call.ids = true;
    ev.u.call.call.group = true;
    ev.u.call.call.dst = dst;
    ev.u.call.call.src = src;
    ev.u.call.call.ranKnown = true;
    ev.u.call.call.ran = ran;
    nxdnStatus_onEvent(&ev, 1000);
}

static void p25Call(uint16_t nac, uint32_t dst, uint32_t src, bool enc)
{
    struct p25Event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = P25_EV_CALL;
    ev.u.call.what = P25_CALL_START;
    ev.u.call.call.ids = true;
    ev.u.call.call.dstKnown = true;
    ev.u.call.call.group = true;
    ev.u.call.call.dst = dst;
    ev.u.call.call.src = src;
    ev.u.call.call.nac = nac;
    ev.u.call.call.encKnown = true;
    ev.u.call.call.encrypted = enc;
    ev.u.call.call.algId = enc ? 0x84 : P25_ALG_CLEAR;
    p25Status_onEvent(&ev, 1000);
}

TEST_CASE("Fast copy reads a DMR call the colour code filter hides",
          "[fastcopy]")
{
    static struct dmrStatus st;
    struct fastCopyIds ids;

    dmrStatus_setFilter(0, 6); // Showing CC 5 only
    dmrStatus_reset(HZ);
    dmr_getStatus(&st);
    fastCopyIds_dmr(&st, HZ, &ids);
    REQUIRE(!ids.codeKnown);
    REQUIRE(!ids.dstKnown);

    dmrCall(1, 3020, 3021234, true);
    dmr_getStatus(&st);
    fastCopyIds_dmr(&st, HZ, &ids);
    REQUIRE(ids.codeKnown);
    REQUIRE(ids.code == 1);
    REQUIRE(ids.dstKnown);
    REQUIRE(ids.group);
    REQUIRE(ids.dst == 3020);
    REQUIRE(ids.srcKnown);
    REQUIRE(ids.src == 3021234);

    /* Another frequency's status says nothing */
    fastCopyIds_dmr(&st, HZ + 12500, &ids);
    REQUIRE(!ids.codeKnown);
    REQUIRE(!ids.dstKnown);

    /* Green: CC 1 shown and sent, TG 3020 called */
    settings_t s;
    memset(&s, 0, sizeof(s));
    fastCopyIds_dmr(&st, HZ, &ids);
    REQUIRE(fastCopyIds_keep(&s, OPMODE_DMR, &ids));
    REQUIRE(s.dmrColourCode == 2);
    REQUIRE(s.dmrTxCc == 2);
    REQUIRE(s.dmrTxTg == 3020);

    /* A retune forgets the call */
    dmrStatus_reset(HZ);
    dmr_getStatus(&st);
    fastCopyIds_dmr(&st, HZ, &ids);
    REQUIRE(!ids.dstKnown);
    dmrStatus_setFilter(0, 0);
}

TEST_CASE("Fast copy keeps no talkgroup from a DMR private call", "[fastcopy]")
{
    static struct dmrStatus st;
    struct fastCopyIds ids;
    settings_t s;

    dmrStatus_reset(HZ);
    dmrCall(7, 3021999, 3021234, false);
    dmr_getStatus(&st);
    fastCopyIds_dmr(&st, HZ, &ids);
    REQUIRE(ids.dstKnown);
    REQUIRE(!ids.group);

    memset(&s, 0, sizeof(s));
    s.dmrTxTg = 91;
    REQUIRE(fastCopyIds_keep(&s, OPMODE_DMR, &ids));
    REQUIRE(s.dmrColourCode == 8);
    REQUIRE(s.dmrTxTg == 91);
}

TEST_CASE("Fast copy reads an NXDN call the RAN filter hides", "[fastcopy]")
{
    static struct nxdnStatus st;
    struct fastCopyIds ids;
    settings_t s;

    nxdnStatus_setFilter(10, false, true); // Showing RAN 9 only
    nxdnStatus_reset(HZ);
    nxdnCall(5, 100, 625);
    nxdn_getStatus(&st);
    fastCopyIds_nxdn(&st, HZ, &ids);
    REQUIRE(ids.codeKnown);
    REQUIRE(ids.code == 5);
    REQUIRE(ids.dstKnown);
    REQUIRE(ids.dst == 100);
    REQUIRE(ids.src == 625);

    memset(&s, 0, sizeof(s));
    REQUIRE(fastCopyIds_keep(&s, OPMODE_NXDN, &ids));
    REQUIRE(s.nxdnRan == 6);
    REQUIRE(s.nxdnTxRan == 6);
    REQUIRE(s.nxdnTxTg == 100);
    nxdnStatus_setFilter(0, false, true);
}

TEST_CASE("Fast copy reads a hidden encrypted P25 call, keeps its talkgroup",
          "[fastcopy]")
{
    static struct p25Status st;
    struct fastCopyIds ids;
    settings_t s;

    p25Status_setFilter(true, true); // Encrypted calls hidden
    p25Status_reset(HZ);
    p25Call(0x293, 102, 1612345, true);
    p25_getStatus(&st);
    fastCopyIds_p25(&st, HZ, &ids);
    REQUIRE(ids.codeKnown);
    REQUIRE(ids.code == 0x293);
    REQUIRE(ids.dstKnown);
    REQUIRE(ids.dst == 102);
    REQUIRE(ids.src == 1612345);

    memset(&s, 0, sizeof(s));
    REQUIRE(fastCopyIds_keep(&s, OPMODE_P25, &ids)); // The talkgroup
    REQUIRE(s.p25TxTg == 102);
    p25Status_setFilter(false, true);
}

TEST_CASE("Fast copy keeps nothing it did not read", "[fastcopy]")
{
    struct fastCopyIds ids;
    settings_t s;

    memset(&ids, 0, sizeof(ids));
    memset(&s, 0, sizeof(s));
    s.dmrColourCode = 3;
    s.nxdnRan = 4;
    REQUIRE(!fastCopyIds_keep(&s, OPMODE_DMR, &ids));
    REQUIRE(!fastCopyIds_keep(&s, OPMODE_NXDN, &ids));
    REQUIRE(s.dmrColourCode == 3);
    REQUIRE(s.nxdnRan == 4);
}
