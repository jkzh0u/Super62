/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * dPMR channels (DPMR_CHANNEL) and their key: the image scripts/chlist.py
 * builds from tests/unit/chlist_dpmr_list.h (CHLIST_IMAGE), read, and
 * written out again by the channel list editor.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <vector>
#include "core/chlist.h"
#include "core/chlist_edit.h"
#include "core/keyring.h"
#include "core/memch.h"

/* OPMODE_DPMR in rtx.h, as chlist.py */
static_assert(OPMODE_DPMR == 9, "rtx.h moved R mode");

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

static int collect(void *ctx, const void *data, size_t len)
{
    auto *v = static_cast<std::vector<uint8_t> *>(ctx);
    const uint8_t *p = static_cast<const uint8_t *>(data);
    v->insert(v->end(), p, p + len);
    return 0;
}

TEST_CASE("dPMR channels carry their channel code", "[chlist][dpmr]")
{
    std::vector<uint8_t> image = load();
    REQUIRE(chlist_open(image.data(), image.size()) == 0);

    static const struct {
        const char *name;
        uint32_t hz;
        uint8_t code;
    } want[] = { { "Any code", 446103125, 0 },
                 { "Code 0", 446109375, 1 },
                 { "Code 63", 446115625, 64 } };
    for (const auto &w : want) {
        int ch = chlist_find(w.name, 32, OPMODE_DPMR);
        REQUIRE(ch >= 0);
        struct chlistChannel c;
        REQUIRE(chlist_channel((size_t)ch, &c));
        CHECK(c.rxHz == w.hz);
        CHECK(c.txHz == w.hz);
        CHECK(c.rxTone == w.code);
        CHECK(c.bandwidth == 0);
        /* No firmware, with R mode or without, transmits there */
        CHECK(chlist_rxOnly(c.mode, c.flags));
        CHECK(c.flags == CHLIST_RX_ONLY);
    }
    REQUIRE(chlist_zoneCount() == 1);
    CHECK(chlist_zoneSize(0) == 2);
    CHECK(chlist_zoneChannel(0, 0) == 1);
}

TEST_CASE("dPMR channels that transmit", "[chlist][dpmr]")
{
    std::vector<uint8_t> image = load();
    REQUIRE(chlist_open(image.data(), image.size()) == 0);

    static const struct {
        const char *name;
        uint32_t rxHz, txHz;
        uint8_t code;
        uint32_t called;
    } want[] = { { "Sends", 446121875, 446121875, 0, 0 },
                 { "Sends to", 446128125, 446128125, 53, 0x1B9200 },
                 { "Repeater", 453000000, 458000000, 8, 0x01FFFF } };
    for (const auto &w : want) {
        int ch = chlist_find(w.name, 32, OPMODE_DPMR);
        REQUIRE(ch >= 0);
        struct chlistChannel c;
        REQUIRE(chlist_channel((size_t)ch, &c));
        CHECK(c.rxHz == w.rxHz);
        CHECK(c.txHz == w.txHz);
        CHECK(c.rxTone == w.code);
        CHECK(chlist_dpmrCalled(c.toneFlags, c.spare) == w.called);
        CHECK_FALSE(chlist_rxOnly(c.mode, c.flags));
        /* Firmware from before it transmitted reads this bit alone */
        CHECK((c.flags & CHLIST_RX_ONLY) != 0);
    }
}

TEST_CASE("A dPMR channel's permission to transmit", "[chlist][dpmr]")
{
    uint8_t f = chlist_withRxOnly(OPMODE_DPMR, CHLIST_RX_ONLY, false);
    CHECK(f == (CHLIST_RX_ONLY | CHLIST_DPMR_TX));
    CHECK_FALSE(chlist_rxOnly(OPMODE_DPMR, f));
    f = chlist_withRxOnly(OPMODE_DPMR, f, true);
    CHECK(f == CHLIST_RX_ONLY);
    CHECK(chlist_rxOnly(OPMODE_DPMR, f));
    /* Not even with no flag at all */
    CHECK(chlist_rxOnly(OPMODE_DPMR, 0));

    /* Saved channels: those saved before it have no mark in the tx code */
    CHECK(memch_dpmrRxOnly(0));
    CHECK(memch_dpmrRxOnly(memch_storeDpmr(64, true)));
    uint8_t tx = memch_storeDpmr(64, false);
    CHECK_FALSE(memch_dpmrRxOnly(tx));
    CHECK((tx & ~MEMCH_DPMR_TX) == 64);
}

TEST_CASE("A dPMR scrambler key is the named channel's only", "[chlist][dpmr]")
{
    std::vector<uint8_t> image = load();
    REQUIRE(chlist_open(image.data(), image.size()) == 0);

    uint8_t alg, key[32] = { 0 };
    int ch = chlist_find("Code 0", 32, OPMODE_DPMR);
    REQUIRE(ch >= 0);
    REQUIRE(chlist_key((size_t)ch, KEYRING_PROTO_DPMR, 0, &alg, key));
    CHECK(alg == KEYRING_ALG_NXDN_SCRAMBLER);
    CHECK((key[0] | key[1] << 8) == 1234);
    CHECK_FALSE(chlist_key((size_t)ch, KEYRING_PROTO_NXDN, 1, &alg, key));

    ch = chlist_find("Code 63", 32, OPMODE_DPMR);
    REQUIRE(ch >= 0);
    CHECK_FALSE(chlist_key((size_t)ch, KEYRING_PROTO_DPMR, 0, &alg, key));
    ch = chlist_find("Code 0", 32, OPMODE_NXDN);
    REQUIRE(ch >= 0);
    CHECK_FALSE(chlist_key((size_t)ch, KEYRING_PROTO_DPMR, 0, &alg, key));
}

TEST_CASE("dPMR channels go through the channel list editor",
          "[chlist][dpmr]")
{
    std::vector<uint8_t> image = load(), out;
    REQUIRE(chlist_open(image.data(), image.size()) == 0);
    che_discard();
    REQUIRE(che_isOpen());
    REQUIRE(che_write(collect, &out) == (int)image.size());
    CHECK(out == image);
}
