/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Scan lists (SCNL, SL and SKIP): read from an image of
 * tests/unit/chlist_scan_list.h, which channels the scan goes to, and kept by
 * the channel editor (core/chlist_edit.h).
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "core/chlist.h"
#include "core/chlist_edit.h"
#include "core/scan_zone.h"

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

static std::vector<uint8_t> written()
{
    std::vector<uint8_t> out;
    REQUIRE(che_write(collect, &out) == (int)out.size());
    return out;
}

static void openList(const std::vector<uint8_t> &image)
{
    REQUIRE(chlist_open(image.data(), image.size()) == 0);
}

/* "A1 B C2 Dx E15x": each channel's name, scan list and SKIP */
static std::string lists()
{
    std::string s;
    for (size_t i = 0; i < chlist_channelCount(); i++) {
        struct chlistChannel c;
        REQUIRE(chlist_channel(i, &c));
        if (i != 0)
            s += " ";
        s += c.name;
        if (chlist_scanList(i) != 0)
            s += std::to_string(chlist_scanList(i));
        if (chlist_skip(i))
            s += "x";
    }
    return s;
}

/* The channels a scan of a list goes to */
static std::string scanned(uint8_t selected)
{
    std::string s;
    for (size_t i = 0; i < chlist_channelCount(); i++) {
        struct chlistChannel c;
        REQUIRE(chlist_channel(i, &c));
        if (scanZone_listed(selected, chlist_scanList(i), chlist_skip(i)))
            s += c.name;
    }
    return s;
}

TEST_CASE("Scan lists are read from the list", "[chlist][scanlist]")
{
    auto image = load();
    openList(image);
    CHECK(lists() == "A1 B C2 Dx E15x");
    CHECK(chlist_scanList(99) == 0);
    CHECK_FALSE(chlist_skip(99));
    chlist_close();
    CHECK(chlist_scanList(0) == 0);
}

TEST_CASE("The scan goes to the list picked, never to SKIP",
          "[chlist][scanlist]")
{
    auto image = load();
    openList(image);
    CHECK(scanned(0) == "ABC");
    CHECK(scanned(1) == "A");
    CHECK(scanned(2) == "C");
    CHECK(scanned(3) == "");
    CHECK(scanned(15) == "");

    /* With a zone: only its channels of the list */
    std::string both;
    for (size_t k = 0; k < chlist_zoneSize(0); k++) {
        int i = chlist_zoneChannel(0, k);
        struct chlistChannel c;
        REQUIRE(chlist_channel((size_t)i, &c));
        if (scanZone_listed(2, chlist_scanList(i), chlist_skip(i)))
            both += c.name;
    }
    CHECK(both == "C");
}

TEST_CASE("Damaged scan lists leave the zones and channels",
          "[chlist][scanlist]")
{
    auto image = load();
    image.back() ^= 1;
    openList(image);
    CHECK(lists() == "A B C D E");
    CHECK(chlist_zoneCount() == 1);
}

TEST_CASE("The editor writes the scan lists back", "[chlist][scanlist]")
{
    auto image = load();
    openList(image);
    che_discard();
    CHECK(written() == image);
}

TEST_CASE("The editor keeps each channel's scan list", "[chlist][scanlist]")
{
    auto image = load();
    openList(image);
    che_discard();

    REQUIRE(che_delete(1) == 0);              /* A C D E */
    REQUIRE(che_move(1, -1) == 0);            /* C A D E */
    struct cheChannel n = {};
    n.name = "N";
    n.rxHz = n.txHz = 146000000;
    REQUIRE(che_insert(1, &n) == 1);          /* C N A D E */
    REQUIRE(che_swap(3, 4) == 0);             /* C N A E D */

    auto out = written();
    openList(out);
    CHECK(lists() == "C2 N A1 E15x Dx");
}

TEST_CASE("Scan lists survive a list without zones", "[chlist][scanlist]")
{
    auto image = load();
    openList(image);
    che_discard();
    REQUIRE(che_zoneDelete(0) == 0);

    auto out = written();
    openList(out);
    CHECK(chlist_zoneCount() == 0);
    CHECK(lists() == "A1 B C2 Dx E15x");
    che_discard();
    CHECK(written() == out);
}
