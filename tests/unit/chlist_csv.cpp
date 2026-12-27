/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The digital modes' rows of a CSV file: the image scripts/chlist.py builds
 * from tests/unit/chlist_csv_list.csv (CHLIST_IMAGE). Which of them transmit,
 * above all.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstring>
#include <vector>
#include "core/chlist.h"

/* rtx/rtx.h opmodes, as scripts/chlist.py writes them */
enum { FM = 1, DMR, M17, TETRA, NXDN, P25, DSTAR, YSF, DPMR };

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

TEST_CASE("CSV rows of the digital modes", "[chlist][csv]")
{
    std::vector<uint8_t> image = load();
    REQUIRE(chlist_open(image.data(), image.size()) == 0);

    static const struct {
        const char *name;
        uint8_t mode;
        uint32_t rx, tx;
        bool sends;
        uint8_t rxTone, txTone;
    } want[] = {
        { "FM", FM, 146940000, 146340000, true, 0, 0x88 },
        { "FM no TX", FM, 146960000, 146960000, false, 0, 0 },
        /* Colour code 7, heard on slot 1, sent on slot 2 */
        { "DMR", DMR, 438500000, 430900000, true, 8 | 1 << 5, 2 },
        { "DMR off", DMR, 438600000, 438600000, false, 0, 0 },
        { "P25", P25, 154500000, 154500000, true, 4001 & 0xff, 4001 >> 8 },
        { "P25 listen", P25, 154600000, 154600000, false, 0, 0 },
        { "NXDN", NXDN, 451100000, 456100000, true, 0, 0 },
        { "NXDN96", NXDN, 451200000, 451200000, true, 0, 0 },
        { "DSTAR", DSTAR, 439100000, 431500000, true, 0, 0 },
        { "YSF", YSF, 439200000, 439200000, false, 0, 0 },
        { "dPMR", DPMR, 446103125, 446103125, true, 13, 0 },
        { "TETRA", TETRA, 425000000, 425000000, false, 0, 0 },
        { "M17", M17, 439300000, 439300000, true, 0, 0 },
    };
    const size_t n = sizeof(want) / sizeof(want[0]);
    /* The last three rows can't be taken */
    REQUIRE(chlist_channelCount() == n);
    for (size_t i = 0; i < n; i++) {
        const auto &w = want[i];
        struct chlistChannel c;
        REQUIRE(chlist_channel(i, &c));
        INFO(w.name);
        CHECK(std::strcmp(c.name, w.name) == 0);
        CHECK(c.mode == w.mode);
        CHECK(c.rxHz == w.rx);
        CHECK(c.txHz == w.tx);
        CHECK(chlist_rxOnly(c.mode, c.flags) == !w.sends);
        /* D-STAR's repeater, FM's tones: checked apart */
        if (w.mode != DSTAR && w.mode != FM) {
            CHECK(c.rxTone == w.rxTone);
            CHECK(c.txTone == w.txTone);
        }
    }

    uint16_t nac = 0, tg = 0;
    uint32_t id = 0;
    CHECK(chlist_p25ChannelNac("P25", 154500000, &nac));
    CHECK(nac == 0x293);
    CHECK(chlist_p25ChannelTx("P25", 154500000, &tg, &id));
    CHECK(tg == 4001);
    CHECK(id == 12345);

    struct chlistChannel c;
    REQUIRE(chlist_channel(8, &c));
    char rpt[9];
    CHECK(chlist_dstarRpt(chlist_dstarWord(c.rxTone, c.txTone, c.toneFlags,
                                           c.spare),
                          rpt));
    CHECK(std::strcmp(rpt, "AB1CDE B") == 0);
    REQUIRE(chlist_channel(10, &c));
    CHECK(chlist_dpmrCalled(c.toneFlags, c.spare) != 0);

    REQUIRE(chlist_zoneCount() == 2);
    CHECK(chlist_zoneSize(0) == 8);
    CHECK(chlist_zoneSize(1) == 5);
    chlist_close();
}
