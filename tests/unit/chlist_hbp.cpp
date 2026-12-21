/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Hytera Basic Privacy keys (KEY(DMR, HBP, ...)) in a channel list: the
 * image scripts/chlist.py builds from tests/unit/chlist_hbp_list.h
 * (CHLIST_IMAGE) keeps each key's length, and the keyring finds it per
 * channel.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstring>
#include <vector>
#include "core/chlist.h"
#include "core/keyring.h"

/* rtx/rtx.h opmodes, as scripts/chlist.py writes them */
static const uint8_t OPMODE_DMR = 2;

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

TEST_CASE("Channel list carries Hytera Basic Privacy keys of three lengths",
          "[chlist][keyring][hbp]")
{
    std::vector<uint8_t> image = load();
    REQUIRE(chlist_open(image.data(), image.size()) == 0);
    REQUIRE(chlist_keyCount() == 4);

    static const struct {
        const char *name;
        unsigned len;
        uint8_t first, last;
    } want[] = {
        { "Hytera 40", 5, 0x01, 0x89 },
        { "Hytera 128", 16, 0x10, 0x1f },
        { "Hytera 256", 32, 0xa0, 0xbf },
    };
    for (const auto &w : want) {
        int ch = chlist_find(w.name, 32, OPMODE_DMR);
        REQUIRE(ch >= 0);

        uint8_t alg = 0, key[32];
        REQUIRE(chlist_key((size_t)ch, KEYRING_PROTO_DMR, 0, &alg, key));
        REQUIRE(alg == KEYRING_ALG_HYTERA_BP);
        REQUIRE(chlist_keyLen((size_t)ch, KEYRING_PROTO_DMR, 0) == w.len);

        /* As the receiver and the transmitter find it */
        const struct keyringEntry *e = keyring_find(KEYRING_PROTO_DMR, 0, ch);
        REQUIRE(e != nullptr);
        REQUIRE(e->alg == KEYRING_ALG_HYTERA_BP);
        REQUIRE(e->keyLen == w.len);
        REQUIRE(e->key[0] == w.first);
        REQUIRE(e->key[w.len - 1] == w.last);
    }
}

TEST_CASE("Hytera Basic Privacy keys serve their own channel only",
          "[chlist][keyring][hbp]")
{
    std::vector<uint8_t> image = load();
    REQUIRE(chlist_open(image.data(), image.size()) == 0);
    keyring_clear();

    /* Home has Motorola's key (every DMR channel), not Hytera's */
    int home = chlist_find("Home", 32, OPMODE_DMR);
    REQUIRE(home >= 0);
    const struct keyringEntry *e = keyring_find(KEYRING_PROTO_DMR, 0, home);
    REQUIRE(e != nullptr);
    REQUIRE(e->alg == KEYRING_ALG_MOTO_BP);
    REQUIRE(e->key[0] == 7);

    /* The VFO gets the key for every channel only */
    e = keyring_find(KEYRING_PROTO_DMR, 0, -1);
    REQUIRE(e != nullptr);
    REQUIRE(e->alg == KEYRING_ALG_MOTO_BP);
}
