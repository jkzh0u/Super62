/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * YSF channels with a separate transmit frequency, TX(hz), as P25's: the
 * image scripts/chlist.py builds from tests/unit/chlist_ysftx_list.h
 * (CHLIST_IMAGE). Channels without it stay simplex; D-STAR has no TX(hz)
 * for now.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstring>
#include <vector>
#include "core/chlist.h"

/* rtx/rtx.h opmodes, as scripts/chlist.py writes them */
static const uint8_t OPMODE_P25 = 6;
static const uint8_t OPMODE_DSTAR = 7;
static const uint8_t OPMODE_YSF = 8;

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

TEST_CASE("YSF and P25 channels take a TX frequency", "[chlist][dv]")
{
    std::vector<uint8_t> image = load();
    REQUIRE(chlist_open(image.data(), image.size()) == 0);

    static const struct {
        const char *name;
        uint8_t mode;
        uint32_t rx, tx;
        bool rxOnly;
    } want[] = {
        { "YSF Simplex", OPMODE_YSF, 438950000, 438950000, true },
        { "YSF Tx", OPMODE_YSF, 438950000, 438950000, false },
        { "YSF Rptr", OPMODE_YSF, 438950000, 431350000, false },
        { "DS Simplex", OPMODE_DSTAR, 439000000, 439000000, true },
        { "DS Tx", OPMODE_DSTAR, 439000000, 439000000, false },
        { "P25 Rptr", OPMODE_P25, 851000000, 806000000, false },
    };
    for (const auto &w : want) {
        int ch = chlist_find(w.name, 32, w.mode);
        REQUIRE(ch >= 0);
        struct chlistChannel c;
        REQUIRE(chlist_channel((size_t)ch, &c));
        CHECK(c.rxHz == w.rx);
        CHECK(c.txHz == w.tx);
        CHECK(((c.flags & CHLIST_RX_ONLY) != 0) == w.rxOnly);
    }
}
