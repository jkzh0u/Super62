/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Privacy keys in a channel list (KEY): the image scripts/chlist.py builds
 * from tests/unit/chlist_keys_list.h (CHLIST_IMAGE), read by core/chlist.h,
 * and the lookup that puts a channel's keys before the keyring's.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstring>
#include <vector>
#include "core/chlist.h"
#include "core/keyring.h"

/* rtx/rtx.h opmodes, as scripts/chlist.py writes them */
static const uint8_t OPMODE_DMR = 2;
static const uint8_t OPMODE_NXDN = 5;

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

static unsigned scrambler(size_t channel, uint8_t keyId)
{
    uint8_t alg = 0, key[32];
    if (!chlist_key(channel, KEYRING_PROTO_NXDN, keyId, &alg, key))
        return 0;
    REQUIRE(alg == KEYRING_ALG_NXDN_SCRAMBLER);
    return key[0] | (key[1] << 8);
}

static unsigned bp(size_t channel)
{
    uint8_t alg = 0, key[32];
    if (!chlist_key(channel, KEYRING_PROTO_DMR, 0, &alg, key))
        return 0;
    REQUIRE(alg == KEYRING_ALG_MOTO_BP);
    return key[0];
}

TEST_CASE("Channel list keys: a channel's own, then every channel's",
          "[chlist][keyring]")
{
    std::vector<uint8_t> image = load();
    REQUIRE(chlist_open(image.data(), image.size()) == 0);
    REQUIRE(chlist_keyCount() == 8);

    // The GO pattern covers the control channel; GO1 Barrie's own key wins
    REQUIRE(scrambler(2, 1) == 777);
    REQUIRE(scrambler(3, 1) == 4321);
    // Another NXDN channel: the key for every channel
    REQUIRE(scrambler(4, 1) == 1234);
    REQUIRE(scrambler(5, 1) == 1234);
    // Key ID 2 only on OnQ Site
    REQUIRE(scrambler(4, 2) == 0x1a2b);
    REQUIRE(scrambler(2, 2) == 0);
    // The VFO: every channel's only
    REQUIRE(scrambler(CHLIST_KEY_EVERY, 1) == 1234);
    REQUIRE(scrambler(CHLIST_KEY_EVERY, 2) == 0);

    // DMR Basic Privacy: Fire Dispatch's own, else every channel's
    REQUIRE(bp(1) == 7);
    REQUIRE(bp(0) == 3);
    REQUIRE(bp(CHLIST_KEY_EVERY) == 3);

    // The other extensions are still read
    REQUIRE(std::strcmp(chlist_nxdnName(100), "Yard") == 0);
}

TEST_CASE("Channel list keys: channels found by name and mode",
          "[chlist][keyring]")
{
    std::vector<uint8_t> image = load();
    REQUIRE(chlist_open(image.data(), image.size()) == 0);

    REQUIRE(chlist_find("GO1 Barrie", 32, OPMODE_NXDN) == 3);
    REQUIRE(chlist_find("Fire Dispatch", 32, OPMODE_DMR) == 1);
    // Same name, other mode; a prefix only; empty
    REQUIRE(chlist_find("Fire Dispatch", 32, OPMODE_NXDN) == -1);
    REQUIRE(chlist_find("GO1", 32, OPMODE_NXDN) == -1);
    REQUIRE(chlist_find("", 32, OPMODE_NXDN) == -1);
    // A name cut short to 31 characters, as channel_t keeps it
    char cut[32];
    std::strncpy(cut, "A channel name thirty-four chars", sizeof(cut) - 1);
    cut[31] = '\0';
    REQUIRE(chlist_find(cut, sizeof(cut), OPMODE_NXDN) == 5);
}

TEST_CASE("Channel list carries a TETRA TEA key", "[chlist][keyring]")
{
    std::vector<uint8_t> image = load();
    REQUIRE(chlist_open(image.data(), image.size()) == 0);

    static const uint8_t want[10] = { 0x00, 0x11, 0x22, 0x33, 0x44,
                                      0x55, 0x66, 0x77, 0x88, 0x99 };
    uint8_t alg = 0, key[32];
    REQUIRE(chlist_key(CHLIST_KEY_EVERY, KEYRING_PROTO_TETRA, 0, &alg, key));
    REQUIRE(alg == KEYRING_ALG_TEA1);
    REQUIRE(std::memcmp(key, want, 10) == 0);

    // Through keyring_find: ten bytes, no keyring entry needed
    const struct keyringEntry *e = keyring_find(KEYRING_PROTO_TETRA, 0, -1);
    REQUIRE(e != nullptr);
    REQUIRE(e->alg == KEYRING_ALG_TEA1);
    REQUIRE(e->keyLen == 10);
    REQUIRE(std::memcmp(e->key, want, 10) == 0);
    keyring_clear();
}

TEST_CASE("Channel list carries a P25 AES-256 transmit key",
          "[chlist][keyring]")
{
    std::vector<uint8_t> image = load();
    REQUIRE(chlist_open(image.data(), image.size()) == 0);

    static const uint8_t want[32] = {
        0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef, 0x01, 0x23, 0x45,
        0x67, 0x89, 0xab, 0xcd, 0xef, 0x01, 0x23, 0x45, 0x67, 0x89, 0xab,
        0xcd, 0xef, 0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef
    };
    /* The P25 channel ("P25 Simplex") is the last one */
    int ch = chlist_find("P25 Simplex", 32, 6 /* OPMODE_P25 */);
    REQUIRE(ch >= 0);

    uint8_t alg = 0, keyId = 0, key[32];
    REQUIRE(chlist_channelKey((size_t)ch, KEYRING_PROTO_P25, &alg, &keyId, key));
    REQUIRE(alg == KEYRING_ALG_AES256);
    REQUIRE(keyId == 5);
    REQUIRE(std::memcmp(key, want, 32) == 0);

    /* A channel with no P25 key: none found */
    REQUIRE_FALSE(
        chlist_channelKey(0, KEYRING_PROTO_P25, &alg, &keyId, key));
}

TEST_CASE("Channel list keys come before the keyring's", "[chlist][keyring]")
{
    std::vector<uint8_t> image = load();
    REQUIRE(chlist_open(image.data(), image.size()) == 0);
    REQUIRE(keyring_loadText("nxdn scrambler 1 999\n"
                             "nxdn scrambler 9 555\n"
                             "dmr bp 0 200\n")
            == 3);

    const struct keyringEntry *e = keyring_find(KEYRING_PROTO_NXDN, 1, 3);
    REQUIRE(e != nullptr);
    REQUIRE(e->alg == KEYRING_ALG_NXDN_SCRAMBLER);
    REQUIRE((e->key[0] | (e->key[1] << 8)) == 4321);
    // Not in the list at all: the keyring's
    e = keyring_find(KEYRING_PROTO_NXDN, 9, 3);
    REQUIRE(e != nullptr);
    REQUIRE((e->key[0] | (e->key[1] << 8)) == 555);
    // The list's key for every channel beats the keyring's
    e = keyring_find(KEYRING_PROTO_DMR, 0, -1);
    REQUIRE(e != nullptr);
    REQUIRE(e->key[0] == 3);
    REQUIRE(keyring_find(KEYRING_PROTO_NXDN, 7, 2) == nullptr);

    // Without the list: the keyring alone
    chlist_close();
    e = keyring_find(KEYRING_PROTO_DMR, 0, 1);
    REQUIRE(e != nullptr);
    REQUIRE(e->key[0] == 200);
    keyring_clear();
}

TEST_CASE("Damaged channel list keys are left out", "[chlist][keyring]")
{
    std::vector<uint8_t> image = load();
    // Flip a key byte, the CRC no longer matches (zones follow the keys)
    size_t keysAt = 0;
    for (size_t i = 0; i + 4 <= image.size(); i++)
        if (std::memcmp(&image[i], "KEYS", 4) == 0)
            keysAt = i;
    REQUIRE(keysAt != 0);
    image[keysAt + 16 + 5] ^= 1;
    REQUIRE(chlist_open(image.data(), image.size()) == 0);
    REQUIRE(chlist_valid());
    REQUIRE(chlist_keyCount() == 0);
    REQUIRE(scrambler(3, 1) == 0);
    REQUIRE(std::strcmp(chlist_nxdnName(100), "Yard") == 0);
    // Cut short: left out too
    image[keysAt + 16 + 5] ^= 1;
    REQUIRE(chlist_open(image.data(), keysAt + 20) == 0);
    REQUIRE(chlist_keyCount() == 0);
}

extern "C" uint32_t chlist_crc32(const void *data, size_t len);

static uint32_t rd32le(const uint8_t *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr32le(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        p[i] = (uint8_t)(v >> (8 * i));
}

TEST_CASE("A list made before 0.6.1 (KEYS v1) keeps its keys and zones",
          "[chlist][zones]")
{
    // Rewrite the keys as 0.6.0 wrote them: version 1, 12-byte records with
    // a 5-byte key, no TETRA keys; the zones move up after them
    std::vector<uint8_t> image = load();
    size_t keysAt = 0;
    for (size_t i = 0; i + 4 <= image.size(); i++)
        if (std::memcmp(&image[i], "KEYS", 4) == 0)
            keysAt = i;
    REQUIRE(keysAt != 0);
    uint16_t n = image[keysAt + 6] | (image[keysAt + 7] << 8);
    uint32_t oldSize = rd32le(&image[keysAt + 8]);
    size_t zoneAt = keysAt + ((oldSize + 3u) & ~3u);

    std::vector<uint8_t> body;
    uint16_t kept = 0;
    for (uint16_t i = 0; i < n; i++) {
        const uint8_t *r = &image[keysAt + 16 + 40 * i];
        /* TEA and AES keys did not exist in v1; drop them from the rebuild */
        if (r[2] == KEYRING_PROTO_TETRA || r[3] == KEYRING_ALG_AES256)
            continue;
        body.insert(body.end(), r, r + 5);
        body.push_back(0);
        body.insert(body.end(), r + 6, r + 11);
        body.push_back(0);
        kept++;
    }
    std::vector<uint8_t> v1(image.begin(), image.begin() + keysAt);
    uint8_t hdr[16] = { 'K', 'E', 'Y', 'S', 1, 0, (uint8_t)kept,
                        (uint8_t)(kept >> 8) };
    wr32le(hdr + 8, 16 + (uint32_t)body.size());
    wr32le(hdr + 12, chlist_crc32(body.data(), body.size()));
    v1.insert(v1.end(), hdr, hdr + 16);
    v1.insert(v1.end(), body.begin(), body.end());
    while (v1.size() % 4)
        v1.push_back(0);
    v1.insert(v1.end(), image.begin() + zoneAt, image.end());

    REQUIRE(chlist_open(v1.data(), v1.size()) == 0);
    REQUIRE(chlist_keyCount() == 6);
    REQUIRE(scrambler(3, 1) == 4321);
    REQUIRE(bp(1) == 7);
    REQUIRE(chlist_zoneCount() == 2);
    REQUIRE(std::strcmp(chlist_zoneName(0), "GO") == 0);
    REQUIRE(chlist_zoneSize(0) == 3);
    chlist_close();
}

TEST_CASE("Channel list zones: named in turn, a name again adds to it",
          "[chlist][zones]")
{
    std::vector<uint8_t> image = load();
    REQUIRE(chlist_open(image.data(), image.size()) == 0);
    REQUIRE(chlist_keyCount() == 8);
    REQUIRE(chlist_zoneCount() == 2);
    REQUIRE(std::strcmp(chlist_zoneName(0), "GO") == 0);
    REQUIRE(std::strcmp(chlist_zoneName(1), "OnQ") == 0);
    REQUIRE(chlist_zoneName(2) == nullptr);
    REQUIRE(chlist_zoneSize(0) == 3);
    REQUIRE(chlist_zoneChannel(0, 0) == 2);
    REQUIRE(chlist_zoneChannel(0, 1) == 3);
    REQUIRE(chlist_zoneChannel(0, 2) == 6);
    REQUIRE(chlist_zoneChannel(0, 3) == -1);
    REQUIRE(chlist_zoneSize(1) == 1);
    REQUIRE(chlist_zoneChannel(1, 0) == 4);
    chlist_close();
    REQUIRE(chlist_zoneCount() == 0);
}
