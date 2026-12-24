/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * NXDN channels with their rate (NXDN_CHANNEL ... NXDN96): the image
 * scripts/chlist.py builds from tests/unit/chlist_nxdn96_list.h
 * (CHLIST_IMAGE), read, and written out again by the channel list editor.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstring>
#include <vector>
#include "core/chlist.h"
#include "core/chlist_edit.h"
#include "core/memch.h"

static_assert(CHLIST_MODE_NXDN == OPMODE_NXDN, "rtx.h moved N mode");

static std::vector<uint8_t> load()
{
    std::vector<uint8_t> image;
    FILE *f = std::fopen(CHLIST_IMAGE, "rb");
    REQUIRE(f != nullptr);
    int c;
    while ((c = std::fgetc(f)) != EOF)
        image.push_back((uint8_t)c);
    std::fclose(f);
    return image;
}

static uint8_t flagsOf(const char *name)
{
    int ch = chlist_find(name, 32, OPMODE_NXDN);
    REQUIRE(ch >= 0);
    struct chlistChannel c;
    REQUIRE(chlist_channel((size_t)ch, &c));
    return c.flags;
}

static int collect(void *ctx, const void *data, size_t len)
{
    auto *v = static_cast<std::vector<uint8_t> *>(ctx);
    const uint8_t *p = static_cast<const uint8_t *>(data);
    v->insert(v->end(), p, p + len);
    return 0;
}

TEST_CASE("NXDN channels carry their rate", "[chlist][nxdn]")
{
    std::vector<uint8_t> image = load();
    REQUIRE(chlist_open(image.data(), image.size()) == 0);

    /* As before the rate was added */
    CHECK(flagsOf("N48") == CHLIST_RX_ONLY);
    CHECK(flagsOf("N48 Tx") == 0);
    CHECK(flagsOf("N48 CC") == (CHLIST_RX_ONLY | CHLIST_CONTROL));
    /* Receive only, also for firmware that does not know the rate */
    CHECK(flagsOf("N96") == (CHLIST_RX_ONLY | CHLIST_NXDN96));
    CHECK(flagsOf("N96 CC")
          == (CHLIST_RX_ONLY | CHLIST_CONTROL | CHLIST_NXDN96));
    CHECK(flagsOf("N96 Trunk")
          == (CHLIST_RX_ONLY | CHLIST_TRAFFIC | CHLIST_NXDN96));
    CHECK(flagsOf("N96 Rx") == (CHLIST_RX_ONLY | CHLIST_NXDN96));

    /* One that transmits: still receive only to firmware that would send
     * NXDN48 there, which reads only that bit */
    for (const char *name : { "N96 Tx", "N96 Tx2" })
        CHECK(flagsOf(name)
              == (CHLIST_RX_ONLY | CHLIST_NXDN96 | CHLIST_NXDN96_TX));

    CHECK(chlist_rxOnly(OPMODE_NXDN, flagsOf("N48")));
    CHECK_FALSE(chlist_rxOnly(OPMODE_NXDN, flagsOf("N48 Tx")));
    CHECK(chlist_rxOnly(OPMODE_NXDN, flagsOf("N96")));
    CHECK(chlist_rxOnly(OPMODE_NXDN, flagsOf("N96 CC")));
    CHECK(chlist_rxOnly(OPMODE_NXDN, flagsOf("N96 Rx")));
    CHECK_FALSE(chlist_rxOnly(OPMODE_NXDN, flagsOf("N96 Tx")));

    /* A P25 channel's NAC shares the bits */
    uint16_t nac = 0;
    REQUIRE(chlist_p25ChannelNac("P25 Nac", 851000000, &nac));
    CHECK(nac == 0x293);
}

TEST_CASE("NXDN rates go through the channel list editor", "[chlist][nxdn]")
{
    std::vector<uint8_t> image = load(), out;
    REQUIRE(chlist_open(image.data(), image.size()) == 0);
    che_discard();
    REQUIRE(che_isOpen());
    REQUIRE(che_write(collect, &out) == (int)image.size());
    CHECK(out == image);

    che_edit(0)->flags |= CHLIST_NXDN96;
    che_edit(3)->flags &= (uint8_t)~CHLIST_NXDN96;
    std::vector<uint8_t> edited;
    REQUIRE(che_write(collect, &edited) == (int)edited.size());
    REQUIRE(chlist_open(edited.data(), edited.size()) == 0);
    CHECK(flagsOf("N48") == (CHLIST_RX_ONLY | CHLIST_NXDN96));
    CHECK(flagsOf("N96") == CHLIST_RX_ONLY);
}

TEST_CASE("NXDN channels: the permission to transmit changed", "[chlist][nxdn]")
{
    const uint8_t N = OPMODE_NXDN, RX = CHLIST_RX_ONLY, R96 = CHLIST_NXDN96,
                  TX96 = CHLIST_NXDN96_TX;
    CHECK(chlist_withRxOnly(N, RX, false) == 0);
    CHECK(chlist_withRxOnly(N, 0, true) == RX);
    CHECK(chlist_withRxOnly(N, RX | R96, false) == (RX | R96 | TX96));
    CHECK(chlist_withRxOnly(N, RX | R96 | TX96, true) == (RX | R96));
    /* The rate changed, the permission kept (the editor's Rate row) */
    CHECK(chlist_withRxOnly(N, 0 ^ R96, false) == (RX | R96 | TX96));
    CHECK(chlist_withRxOnly(N, (RX | R96 | TX96) ^ R96, false) == 0);
    CHECK(chlist_withRxOnly(N, (RX | R96) ^ R96, true) == RX);
    CHECK(chlist_withRxOnly(N, RX ^ R96, true) == (RX | R96));
    /* P25's NAC is in the same bits: not touched */
    CHECK(chlist_rxOnly(CHLIST_MODE_P25, 0xf9));
    CHECK_FALSE(chlist_rxOnly(CHLIST_MODE_P25, 0xf8));
    CHECK(chlist_withRxOnly(CHLIST_MODE_P25, 0xf8, true) == 0xf9);
    CHECK(chlist_withRxOnly(CHLIST_MODE_P25, 0xf9, false) == 0xf8);
}

TEST_CASE("Saved NXDN96 channels are receive only to older firmware",
          "[memch][nxdn]")
{
    for (uint8_t rate : { 0, MEMCH_NXDN96 })
        for (uint8_t ran : { 0, 1, 64 })
            for (bool rxOnly : { false, true }) {
                uint8_t rx = rate | 6, tx = ran;
                bool stored = memch_storeNxdn96(rx, &tx, rxOnly);
                CHECK(stored == (rxOnly || rate != 0));
                CHECK((tx & ~MEMCH_NXDN96_TX) == ran);
                CHECK(memch_nxdnRxOnly(rx, tx, stored) == rxOnly);
            }
    /* Saved before NXDN96 could transmit: receive only, whatever its mark */
    CHECK(memch_nxdnRxOnly(MEMCH_NXDN96, 0, false));
}
