/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <string.h>
#include <string>
#include <vector>
#include "protocols/DMR/DmrAlias.h"

/* Talker alias link controls, as a radio sends them */
static std::vector<std::vector<uint8_t> > aliasLcs(unsigned format,
                                                    unsigned length,
                                                    const std::vector<unsigned> &units,
                                                    unsigned unitBits)
{
    uint8_t data[28];
    memset(data, 0, sizeof(data));
    auto setBit = [&](unsigned i, unsigned v) {
        if (v)
            data[i / 8] |= (uint8_t)(0x80 >> (i % 8));
    };
    setBit(0, (format >> 1) & 1);
    setBit(1, format & 1);
    for (unsigned k = 0; k < 5; k++)
        setBit(2 + k, (length >> (4 - k)) & 1);
    unsigned pos = (format == 0) ? 7 : 8;
    for (unsigned u : units) {
        for (unsigned k = 0; k < unitBits; k++)
            setBit(pos + k, (u >> (unitBits - 1 - k)) & 1);
        pos += unitBits;
    }
    unsigned parts = (pos + 55) / 56;
    std::vector<std::vector<uint8_t> > out;
    for (unsigned p = 0; p < parts; p++) {
        std::vector<uint8_t> lc(9, 0);
        lc[0] = (uint8_t)(4 + p);
        lc[1] = 0;
        memcpy(&lc[2], &data[7 * p], 7);
        out.push_back(lc);
    }
    return out;
}

static std::vector<unsigned> chars(const char *s)
{
    std::vector<unsigned> v;
    for (; *s; s++)
        v.push_back((uint8_t)*s);
    return v;
}

/* Feed the parts in this order; the text once complete, "" if never */
static std::string feed(struct dmrAlias *a,
                        const std::vector<std::vector<uint8_t> > &lcs,
                        const std::vector<unsigned> &order)
{
    char out[DMR_ALIAS_LEN];
    std::string got;
    for (unsigned i : order) {
        if (dmrAlias_take(a, lcs[i].data(), out))
            got = out;
    }
    return got;
}

TEST_CASE("DMR talker alias in 7 bit characters", "[dmr][alias]")
{
    struct dmrAlias a;
    dmrAlias_reset(&a);
    const char *name = "VE3ABC Jackson";
    auto lcs = aliasLcs(0, strlen(name), chars(name), 7);
    REQUIRE(lcs.size() == 2);

    char out[DMR_ALIAS_LEN];
    REQUIRE_FALSE(dmrAlias_take(&a, lcs[0].data(), out)); /* Header only */
    REQUIRE(dmrAlias_take(&a, lcs[1].data(), out));
    REQUIRE(std::string(out) == name);
    /* Handed over once */
    REQUIRE_FALSE(dmrAlias_take(&a, lcs[0].data(), out));
    REQUIRE_FALSE(dmrAlias_take(&a, lcs[1].data(), out));
}

TEST_CASE("DMR talker alias with its blocks before its header",
          "[dmr][alias]")
{
    struct dmrAlias a;
    dmrAlias_reset(&a);
    const char *name = "VA3XYZ";
    auto lcs = aliasLcs(1, strlen(name) + 4, chars("VA3XYZ    "), 8);
    REQUIRE(feed(&a, lcs, {1, 0}) == "VA3XYZ"); /* Padding trimmed */
}

TEST_CASE("DMR talker alias, the longest 7 bit one", "[dmr][alias]")
{
    struct dmrAlias a;
    dmrAlias_reset(&a);
    const char *name = "ABCDEFGHIJKLMNOPQRSTUVWXYZ01234"; /* 31 */
    auto lcs = aliasLcs(0, 31, chars(name), 7);
    REQUIRE(lcs.size() == 4);
    REQUIRE(feed(&a, lcs, {3, 0, 2}).empty());
    char out[DMR_ALIAS_LEN];
    REQUIRE(dmrAlias_take(&a, lcs[1].data(), out));
    REQUIRE(std::string(out) == name);
}

TEST_CASE("DMR talker alias in UTF-8 and UTF-16", "[dmr][alias]")
{
    struct dmrAlias a;
    dmrAlias_reset(&a);
    /* "Jos\xc3\xa9 1": é is two bytes, shown as one '?' */
    std::vector<unsigned> utf8 = {'J', 'o', 's', 0xc3, 0xa9, ' ', '1'};
    auto lcs = aliasLcs(2, utf8.size(), utf8, 8);
    REQUIRE(feed(&a, lcs, {0, 1}) == "Jos? 1");

    dmrAlias_reset(&a);
    std::vector<unsigned> utf16 = {'K', 0x4e2d, '9'};
    lcs = aliasLcs(3, 3, utf16, 16);
    REQUIRE(feed(&a, lcs, {0}) == "K?9");
}

TEST_CASE("DMR talker alias: another alias, other link controls",
          "[dmr][alias]")
{
    struct dmrAlias a;
    dmrAlias_reset(&a);
    auto one = aliasLcs(0, 3, chars("ONE"), 7);
    auto two = aliasLcs(0, 3, chars("TWO"), 7);
    REQUIRE(feed(&a, one, {0}) == "ONE");
    /* A new header (same format and length, other text) starts again */
    REQUIRE(feed(&a, two, {0}) == "TWO");

    /* A voice call's link control, and a vendor's FLCO 4, are no alias */
    uint8_t group[9] = {0, 0, 0, 0, 0, 9, 0, 0, 1};
    uint8_t vendor[9] = {4, 0x10, 0x42, 1, 2, 3, 4, 5, 6};
    char out[DMR_ALIAS_LEN];
    REQUIRE_FALSE(dmrAlias_isAlias(group));
    REQUIRE_FALSE(dmrAlias_isAlias(vendor));
    REQUIRE_FALSE(dmrAlias_take(&a, group, out));
    REQUIRE_FALSE(dmrAlias_take(&a, vendor, out));
}
