/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Where channels are: PLACE in a channel list image (CHLIST_IMAGE, built from
 * tests/unit/places_list.h), and the places of saved channels and the orbits
 * kept in flash (drivers/NVM/places_flash.h), with power lost while writing.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstring>
#include <vector>
#include "core/chlist.h"
#include "core/nvmem_device.h"
#include "core/places.h"
#include "core/satstore.h"

/* A flash in RAM that can stop writing, as at a loss of power */
static uint8_t flash[16 * 1024];
static int writesLeft = -1; /* -1: no limit */

static int flashRead(const struct nvmDevice *, uint32_t at, void *data,
                     size_t len)
{
    std::memcpy(data, flash + at, len);
    return 0;
}

static int flashWrite(const struct nvmDevice *, uint32_t at, const void *data,
                      size_t len)
{
    if (writesLeft == 0)
        return -1;
    if (writesLeft > 0)
        writesLeft--;
    for (size_t i = 0; i < len; i++)
        flash[at + i] &= static_cast<const uint8_t *>(data)[i];
    return 0;
}

static int flashErase(const struct nvmDevice *, uint32_t at, size_t len)
{
    if (writesLeft == 0)
        return -1;
    std::memset(flash + at, 0xff, len);
    return 0;
}

static const struct nvmOps ops = { flashRead, flashWrite, flashErase, NULL };
static const struct nvmInfo info = { 1, 4096, 100000, NVM_FLASH };
static const struct nvmDevice eflash = { NULL, &ops, &info };

#define PLACES_BANK0 0u
#define SATS_BANK0 8192u
#define BUILD_ASSERT(cond, msg) static_assert(cond, msg)
#include "drivers/NVM/places_flash.h"

static std::vector<uint8_t> image()
{
    std::vector<uint8_t> b;
    FILE *f = std::fopen(CHLIST_IMAGE, "rb");
    REQUIRE(f != nullptr);
    int c;
    while ((c = std::fgetc(f)) != EOF)
        b.push_back((uint8_t)c);
    std::fclose(f);
    return b;
}

TEST_CASE("PLACE gives the channels after it a position", "[places]")
{
    std::vector<uint8_t> b = image();
    REQUIRE(chlist_open(b.data(), b.size()) == 0);
    CHECK(chlist_channelCount() == 6);
    REQUIRE(chlist_placeCount() == 4);
    size_t channel;
    int32_t lat, lon;
    REQUIRE(chlist_placeAt(0, &channel, &lat, &lon));
    CHECK(channel == 1);
    CHECK(lat == 43642600);
    CHECK(lon == -79387100);
    REQUIRE(chlist_placeAt(3, &channel, &lat, &lon));
    CHECK(channel == 5);
    CHECK(lat == -33868800);
    CHECK(lon == 151209300);
    CHECK_FALSE(chlist_placeAt(4, &channel, &lat, &lon));
}

TEST_CASE("Damaged places are left out, the channels stay", "[places]")
{
    std::vector<uint8_t> b = image();
    /* The last bytes of the image are the last place */
    b[b.size() - 2] ^= 1;
    REQUIRE(chlist_open(b.data(), b.size()) == 0);
    CHECK(chlist_channelCount() == 6);
    CHECK(chlist_placeCount() == 0);
    chlist_close();
    CHECK(chlist_placeCount() == 0);
}

TEST_CASE("Saved channels' places, over a loss of power", "[places]")
{
    std::memset(flash, 0xff, sizeof(flash));
    writesLeft = -1;
    placesUsed = -2;
    struct place out;
    const struct place a = { 1000000, -2000000 }, c = { 3, 4 };
    CHECK_FALSE(places_get(0, 145000000, &out));
    REQUIRE(places_set(0, 145000000, &a) == 0);
    REQUIRE(places_set(199, 430000000, &c) == 0);
    REQUIRE(places_get(0, 145000000, &out));
    CHECK(out.lat == a.lat);
    CHECK(out.lon == a.lon);
    /* Another channel in that slot has no place */
    CHECK_FALSE(places_get(0, 146000000, &out));

    /* Power lost at every write of a change: the old places stay */
    for (int n = 0; n < 14; n++) {
        writesLeft = n;
        const int result = places_set(5, 145500000, &c);
        writesLeft = -1;
        placesUsed = -2; /* As after power on */
        REQUIRE(places_get(0, 145000000, &out));
        REQUIRE(places_get(199, 430000000, &out));
        CHECK(places_get(5, 145500000, &out) == (result == 0));
    }

    REQUIRE(places_set(0, 0, NULL) == 0);
    CHECK_FALSE(places_get(0, 145000000, &out));
    CHECK(places_get(199, 430000000, &out));
}

TEST_CASE("Orbits kept in flash", "[places]")
{
    std::memset(flash, 0xff, sizeof(flash));
    writesLeft = -1;

    struct {
        struct satsHeader h;
        struct satRecord r;
    } in, out;
    std::memset(&in, 0, sizeof(in));
    std::memcpy(in.h.magic, "SATS", 4);
    in.h.version = 1;
    in.h.count = 1;
    in.h.size = sizeof(in);
    std::snprintf(in.r.name, sizeof(in.r.name), "ONE");
    in.h.crc = chlist_crc32(&in.r, sizeof(in.r));

    CHECK(sats_load(&out, sizeof(out)) == 0);
    REQUIRE(sats_store(&in, sizeof(in)) == 0);
    REQUIRE(sats_load(&out, sizeof(out)) == sizeof(in));
    CHECK(std::strcmp(out.r.name, "ONE") == 0);

    std::snprintf(in.r.name, sizeof(in.r.name), "TWO");
    in.h.crc = chlist_crc32(&in.r, sizeof(in.r));
    for (int n = 0; n < 2; n++) {
        writesLeft = n;
        CHECK(sats_store(&in, sizeof(in)) != 0);
        writesLeft = -1;
        REQUIRE(sats_load(&out, sizeof(out)) == sizeof(in));
        CHECK(std::strcmp(out.r.name, "ONE") == 0);
    }
    REQUIRE(sats_store(&in, sizeof(in)) == 0);
    REQUIRE(sats_load(&out, sizeof(out)) == sizeof(in));
    CHECK(std::strcmp(out.r.name, "TWO") == 0);
    CHECK(sats_store(&in, sizeof(in) - 1) != 0);
}
