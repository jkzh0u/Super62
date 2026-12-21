/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * AES-128 / AES-256 OFB keystream (core/aes.h) against the FIPS-197 and
 * NIST SP 800-38A known-answer vectors. The first OFB block equals
 * AES-encrypt(IV), so a one-block keystream is an ECB known-answer test.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstring>
#include <vector>
#include "core/aes.h"

static std::vector<uint8_t> hex(const char *s)
{
    std::vector<uint8_t> v;
    for (; s[0] && s[1]; s += 2) {
        auto nyb = [](char c) {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return c - 'A' + 10;
        };
        v.push_back((uint8_t)((nyb(s[0]) << 4) | nyb(s[1])));
    }
    return v;
}

static std::vector<uint8_t> ks(const char *key, const char *iv, unsigned n)
{
    auto k = hex(key);
    auto v = hex(iv);
    std::vector<uint8_t> out(n * 16);
    aes_ofbKeystream(k.data(), k.size(), v.data(), out.data(), n);
    return out;
}

TEST_CASE("AES-256 one OFB block is AES-encrypt(IV) (FIPS-197)")
{
    /* key 00..1f, IV 0011..eeff -> 8ea2b7ca516745bfeafc49904b496089 */
    REQUIRE(ks("000102030405060708090a0b0c0d0e0f"
               "101112131415161718191a1b1c1d1e1f",
               "00112233445566778899aabbccddeeff", 1)
            == hex("8ea2b7ca516745bfeafc49904b496089"));
}

TEST_CASE("AES-128 one OFB block is AES-encrypt(IV) (FIPS-197)")
{
    REQUIRE(ks("000102030405060708090a0b0c0d0e0f",
               "00112233445566778899aabbccddeeff", 1)
            == hex("69c4e0d86a7b0430d8cdb78070b4c55a"));
}

TEST_CASE("AES-128 OFB two-block chain (NIST SP 800-38A)")
{
    /* OFB feeds the encrypted block back, so block 1 is E(E(IV)). */
    REQUIRE(ks("2b7e151628aed2a6abf7158809cf4f3c",
               "000102030405060708090a0b0c0d0e0f", 2)
            == hex("50fe67cc996d32b6da0937e99bafec60"
                   "d9a4dada0892239f6b8b3d7680e15674"));
}

TEST_CASE("An unsupported key size writes nothing")
{
    uint8_t key[20] = { 0 };
    uint8_t iv[16] = { 0 };
    uint8_t out[16];
    std::memset(out, 0xa5, sizeof(out));
    aes_ofbKeystream(key, sizeof(key), iv, out, 1);
    for (unsigned i = 0; i < sizeof(out); i++)
        REQUIRE(out[i] == 0xa5);
}
