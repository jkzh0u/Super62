/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Channel list image checks, on the image scripts/chlist.py builds from
 * tests/unit/tetra_ids_list.h (CHLIST_IMAGE).
 */

#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "core/chlist.h"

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

/** Recompute the CRC after changing the image */
static void reseal(std::vector<uint8_t> &image)
{
    uint32_t crc = chlist_crc32(image.data() + CHLIST_HEADER_SIZE,
                                image.size() - CHLIST_HEADER_SIZE);
    for (int i = 0; i < 4; i++)
        image[12 + i] = (uint8_t)(crc >> (8 * i));
}

TEST_CASE("Channel list CRC is CRC-32", "[chlist]")
{
    REQUIRE(chlist_crc32("123456789", 9) == 0xcbf43926u);
}

TEST_CASE("Channel list image is read", "[chlist]")
{
    std::vector<uint8_t> image = load();

    REQUIRE(chlist_open(image.data(), image.size()) == 0);
    REQUIRE(chlist_valid());
    REQUIRE(chlist_filterCount() == 3);
    REQUIRE(std::strcmp(chlist_filterName(0), "Subway") == 0);
    REQUIRE(chlist_filterName(3) == nullptr);

    struct chlistId id;
    REQUIRE(chlist_id(0, &id));
    REQUIRE(id.ssi != 0);
    REQUIRE(!chlist_id(chlist_idCount(), &id));

    struct chlistRange r;
    REQUIRE(chlist_rangeCount() > 0);
    REQUIRE(chlist_range(0, &r));
    REQUIRE(std::string(r.format).find("%u") != std::string::npos);

    // More room than the image is fine
    image.resize(image.size() + 100, 0xff);
    REQUIRE(chlist_open(image.data(), image.size()) == 0);
}

TEST_CASE("Damaged channel list images are refused", "[chlist]")
{
    const std::vector<uint8_t> good = load();
    std::vector<uint8_t> image;

    // Erased flash, or too small
    std::vector<uint8_t> erased(4096, 0xff);
    REQUIRE(chlist_open(erased.data(), erased.size()) == -1);
    REQUIRE(chlist_open(good.data(), 16) == -1);
    REQUIRE(chlist_open(nullptr, 0) == -1);

    // Another version; version 1, without priorities, is still read
    image = good;
    image[4] = CHLIST_VERSION + 1;
    REQUIRE(chlist_open(image.data(), image.size()) == -2);
    image[4] = 0;
    REQUIRE(chlist_open(image.data(), image.size()) == -2);
    image[4] = 1;
    REQUIRE(chlist_open(image.data(), image.size()) == 0);

    // Cut short
    REQUIRE(chlist_open(good.data(), good.size() - 1) == -3);

    // A byte changed
    image = good;
    image[CHLIST_HEADER_SIZE] ^= 1;
    REQUIRE(chlist_open(image.data(), image.size()) == -4);

    // A name format that is not one %u, CRC fixed
    image = good;
    static const char pct[] = "%u";
    auto at = std::search(image.begin(), image.end(), pct, pct + 2);
    REQUIRE(at != image.end());
    at[1] = 's';
    reseal(image);
    REQUIRE(chlist_open(image.data(), image.size()) == -5);

    // A name past the strings, CRC fixed
    image = good;
    image[CHLIST_HEADER_SIZE + 8] = 0xff; // first channel's name
    image[CHLIST_HEADER_SIZE + 9] = 0xff;
    reseal(image);
    REQUIRE(chlist_open(image.data(), image.size()) == -5);

    // After a refusal the list is empty
    REQUIRE(!chlist_valid());
    REQUIRE(chlist_filterCount() == 0);
    REQUIRE(chlist_idCount() == 0);
    REQUIRE(chlist_channelCount() == 0);
    REQUIRE(chlist_dmrCount() == 0);
}

/** A DMR contacts extension (core/chlist.h) for an image */
static std::vector<uint8_t> dmrExtension()
{
    static const char names[] = "Radio One\0Radio Two";
    std::vector<uint8_t> rest;
    auto put32 = [](std::vector<uint8_t> &v, uint32_t x) {
        for (int i = 0; i < 4; i++)
            v.push_back((uint8_t)(x >> (8 * i)));
    };
    put32(rest, 1234567);
    put32(rest, 0);
    put32(rest, 7654321);
    put32(rest, 10);
    /* Channel 3 (index 2), key ID 1, key 0012345678 */
    static const uint8_t key[] = { 2, 0, 1, 0x00, 0x12, 0x34, 0x56, 0x78 };
    rest.insert(rest.end(), key, key + sizeof(key));
    rest.insert(rest.end(), names, names + sizeof(names));

    std::vector<uint8_t> ext = { 'D', 'M', 'R', 'C', 2, 0, 2, 0 };
    put32(ext, (uint32_t)(20 + rest.size()));
    put32(ext, chlist_crc32(rest.data(), rest.size()));
    ext.push_back(1); /* One key */
    ext.push_back(0);
    ext.push_back(0);
    ext.push_back(0);
    ext.insert(ext.end(), rest.begin(), rest.end());
    return ext;
}

TEST_CASE("DMR contacts follow the channel list image", "[chlist]")
{
    std::vector<uint8_t> good = load();
    std::vector<uint8_t> image = good;
    image.resize((image.size() + 3) & ~(size_t)3, 0);
    size_t extAt = image.size();
    std::vector<uint8_t> ext = dmrExtension();
    image.insert(image.end(), ext.begin(), ext.end());

    REQUIRE(chlist_open(image.data(), image.size()) == 0);
    REQUIRE(chlist_dmrCount() == 2);
    REQUIRE(std::strcmp(chlist_dmrName(1234567), "Radio One") == 0);
    REQUIRE(std::strcmp(chlist_dmrName(7654321), "Radio Two") == 0);
    REQUIRE(chlist_dmrName(1111111) == nullptr);

    uint32_t cid = 0;
    const char *cname = nullptr;
    REQUIRE(chlist_dmrContact(0, &cid, &cname));
    REQUIRE(cid == 1234567);
    REQUIRE(std::strcmp(cname, "Radio One") == 0);
    REQUIRE(chlist_dmrContact(1, &cid, &cname));
    REQUIRE(cid == 7654321);
    REQUIRE_FALSE(chlist_dmrContact(2, &cid, &cname));
    /* The same two through chlist_nameAt, which lists every type */
    REQUIRE(chlist_nameAt(0, &cid, &cname));
    REQUIRE(cid == 1234567);
    REQUIRE(chlist_nameAt(1, &cid, &cname));
    REQUIRE(std::strcmp(cname, "Radio Two") == 0);
    REQUIRE_FALSE(chlist_nameAt(2, &cid, &cname));

    uint8_t k[5], kid = 0;
    REQUIRE(chlist_dmrKey(2, k, &kid));
    REQUIRE(kid == 1);
    static const uint8_t want[] = { 0x00, 0x12, 0x34, 0x56, 0x78 };
    REQUIRE(std::memcmp(k, want, 5) == 0);
    REQUIRE_FALSE(chlist_dmrKey(0, k, &kid));

    // The image alone: no contacts, the image still read
    REQUIRE(chlist_open(good.data(), good.size()) == 0);
    REQUIRE(chlist_dmrCount() == 0);
    REQUIRE(chlist_dmrName(1234567) == nullptr);

    // A damaged extension is left out, the image used
    image[extAt + 20] ^= 1;
    REQUIRE(chlist_open(image.data(), image.size()) == 0);
    REQUIRE(chlist_valid());
    REQUIRE(chlist_dmrCount() == 0);
    REQUIRE_FALSE(chlist_dmrKey(2, k, &kid));
    image[extAt + 20] ^= 1;

    // Cut short: left out too
    REQUIRE(chlist_open(image.data(), image.size() - 1) == 0);
    REQUIRE(chlist_dmrCount() == 0);

    // Closing forgets them
    REQUIRE(chlist_open(image.data(), image.size()) == 0);
    chlist_close();
    REQUIRE(chlist_dmrCount() == 0);
}

/** A names-only extension (no keys) of the given records: id word, name */
static std::vector<uint8_t>
namesExtension(const std::vector<std::pair<uint32_t, std::string>> &recs)
{
    auto put32 = [](std::vector<uint8_t> &v, uint32_t x) {
        for (int i = 0; i < 4; i++)
            v.push_back((uint8_t)(x >> (8 * i)));
    };
    std::vector<uint8_t> rest, names;
    for (const auto &r : recs) {
        put32(rest, r.first);
        put32(rest, (uint32_t)names.size());
        names.insert(names.end(), r.second.begin(), r.second.end());
        names.push_back(0);
    }
    rest.insert(rest.end(), names.begin(), names.end());
    std::vector<uint8_t> ext = { 'D', 'M', 'R', 'C', 2, 0, 0, 0 };
    ext[6] = (uint8_t)recs.size();
    put32(ext, (uint32_t)(20 + rest.size()));
    put32(ext, chlist_crc32(rest.data(), rest.size()));
    for (int i = 0; i < 4; i++)
        ext.push_back(0); /* No keys */
    ext.insert(ext.end(), rest.begin(), rest.end());
    return ext;
}

TEST_CASE("P25 talkgroups share the names with their flags", "[chlist]")
{
    std::vector<uint8_t> image = load();
    image.resize((image.size() + 3) & ~(size_t)3, 0);
    std::vector<uint8_t> ext = namesExtension({
        { 4321, "Radio" },
        { 105 | CHLIST_NXDN_NAME, "NXDN 105" },
        { 105 | CHLIST_P25_NAME, "Events" },
        { 114 | CHLIST_P25_NAME | (15u << CHLIST_P25_PRIO_SHIFT), "Alarm" },
        { 303 | CHLIST_P25_NAME | CHLIST_P25_ENC, "Secure" },
        { 7 | CHLIST_P25_NAME | CHLIST_P25_SKIP, "Skipped" },
    });
    image.insert(image.end(), ext.begin(), ext.end());
    REQUIRE(chlist_open(image.data(), image.size()) == 0);

    const char *name = nullptr;
    uint8_t prio = 99;
    bool skip = true, enc = true;
    REQUIRE(chlist_p25Talkgroup(105, &name, &prio, &skip, &enc));
    REQUIRE(std::strcmp(name, "Events") == 0);
    REQUIRE(prio == 0);
    REQUIRE_FALSE(skip);
    REQUIRE_FALSE(enc);
    REQUIRE(chlist_p25Talkgroup(114, &name, &prio, nullptr, nullptr));
    REQUIRE(std::strcmp(name, "Alarm") == 0);
    REQUIRE(prio == 15);
    REQUIRE(chlist_p25Talkgroup(303, nullptr, nullptr, &skip, &enc));
    REQUIRE(enc);
    REQUIRE_FALSE(skip);
    REQUIRE(chlist_p25Talkgroup(7, nullptr, nullptr, &skip, &enc));
    REQUIRE(skip);
    // Not a P25 talkgroup: neither the DMR ID nor the NXDN name
    REQUIRE_FALSE(
        chlist_p25Talkgroup(4321, nullptr, nullptr, nullptr, nullptr));
    REQUIRE_FALSE(chlist_p25Talkgroup(106, nullptr, nullptr, nullptr, nullptr));
    // The others keep theirs; P25 names are not DMR contacts
    REQUIRE(std::strcmp(chlist_nxdnName(105), "NXDN 105") == 0);
    REQUIRE(std::strcmp(chlist_dmrName(4321), "Radio") == 0);
    uint32_t id = 0;
    REQUIRE(chlist_dmrContact(0, &id, &name));
    REQUIRE(id == 4321);
    REQUIRE_FALSE(chlist_dmrContact(1, &id, &name));
    chlist_close();
}

/** A talkgroup filters extension of the given entries: key, filter mask */
static std::vector<uint8_t>
filtersExtension(const std::vector<std::pair<uint32_t, uint32_t>> &recs)
{
    auto put32 = [](std::vector<uint8_t> &v, uint32_t x) {
        for (int i = 0; i < 4; i++)
            v.push_back((uint8_t)(x >> (8 * i)));
    };
    std::vector<uint8_t> body;
    for (const auto &r : recs) {
        put32(body, r.first);
        put32(body, r.second);
    }
    std::vector<uint8_t> ext = { 'T', 'G', 'F', 'M', 1, 0, 0, 0 };
    ext[6] = (uint8_t)recs.size();
    put32(ext, (uint32_t)(16 + body.size()));
    put32(ext, chlist_crc32(body.data(), body.size()));
    ext.insert(ext.end(), body.begin(), body.end());
    return ext;
}

TEST_CASE("NXDN and P25 talkgroups belong to filters", "[chlist]")
{
    std::vector<uint8_t> good = load();
    good.resize((good.size() + 3) & ~(size_t)3, 0);
    std::vector<uint8_t> names = namesExtension({
        { 100 | CHLIST_NXDN_NAME, "Yard" },
        { 200 | CHLIST_NXDN_NAME, "Depot" },
        { 300 | CHLIST_P25_NAME, "Fire" },
    });
    good.insert(good.end(), names.begin(), names.end());
    std::vector<uint8_t> image = good;
    image.resize((image.size() + 3) & ~(size_t)3, 0);
    size_t tgfAt = image.size();
    std::vector<uint8_t> ext = filtersExtension({
        { 100 | CHLIST_NXDN_NAME, 1u << 2 },
        { 300 | CHLIST_P25_NAME, (1u << 1) | (1u << 2) },
        { 400 | CHLIST_NXDN_NAME, 0x7ffffffeu },
    });
    image.insert(image.end(), ext.begin(), ext.end());
    REQUIRE(chlist_open(image.data(), image.size()) == 0);

    REQUIRE(chlist_nxdnFilters(100) == 1u << 2);
    REQUIRE(chlist_nxdnFilters(200) == 0);
    REQUIRE(chlist_p25Filters(300) == ((1u << 1) | (1u << 2)));
    // Same number, other mode: not the NXDN talkgroup's
    REQUIRE(chlist_p25Filters(100) == 0);

    // Filter 2 has NXDN talkgroups: only those pass
    REQUIRE(chlist_filterUsed(CHLIST_NXDN_NAME, 2));
    REQUIRE(chlist_tgPasses(CHLIST_NXDN_NAME, 100, 2));
    REQUIRE_FALSE(chlist_tgPasses(CHLIST_NXDN_NAME, 200, 2));
    REQUIRE_FALSE(chlist_tgPasses(CHLIST_NXDN_NAME, 999, 2));
    // Filter 1 has none: it does not apply to NXDN, all pass
    REQUIRE_FALSE(chlist_filterUsed(CHLIST_NXDN_NAME, 1));
    REQUIRE(chlist_tgPasses(CHLIST_NXDN_NAME, 200, 1));
    // In every filter (TF_EVERY): passes them all, and makes none NXDN's
    REQUIRE(chlist_tgPasses(CHLIST_NXDN_NAME, 400, 2));
    REQUIRE_FALSE(chlist_filterUsed(CHLIST_NXDN_NAME, 3));
    REQUIRE_FALSE(chlist_filterUsed(CHLIST_NXDN_NAME, 30));
    // "All" always
    REQUIRE_FALSE(chlist_filterUsed(CHLIST_NXDN_NAME, 0));
    REQUIRE(chlist_tgPasses(CHLIST_NXDN_NAME, 999, 0));
    // P25: in both filters, another talkgroup in neither
    REQUIRE(chlist_tgPasses(CHLIST_P25_NAME, 300, 1));
    REQUIRE(chlist_tgPasses(CHLIST_P25_NAME, 300, 2));
    REQUIRE_FALSE(chlist_tgPasses(CHLIST_P25_NAME, 301, 1));
    // The names are still read
    REQUIRE(std::strcmp(chlist_nxdnName(100), "Yard") == 0);

    // Without the filters: names only, every call passes
    REQUIRE(chlist_open(good.data(), good.size()) == 0);
    REQUIRE(std::strcmp(chlist_nxdnName(100), "Yard") == 0);
    REQUIRE(chlist_nxdnFilters(100) == 0);
    REQUIRE(chlist_tgPasses(CHLIST_NXDN_NAME, 200, 2));

    // Damaged: left out, the rest used
    image[tgfAt + 16] ^= 1;
    REQUIRE(chlist_open(image.data(), image.size()) == 0);
    REQUIRE(chlist_nxdnFilters(100) == 0);
    REQUIRE(std::strcmp(chlist_nxdnName(100), "Yard") == 0);
    image[tgfAt + 16] ^= 1;

    // Closing forgets them
    REQUIRE(chlist_open(image.data(), image.size()) == 0);
    chlist_close();
    REQUIRE(chlist_nxdnFilters(100) == 0);
}
