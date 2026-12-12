/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstring>
#include "protocols/DMR/DmrCrypt.h"

TEST_CASE("Motorola Basic Privacy index 1 produces its known keystream",
          "[dmr][crypt][bp]")
{
    /*
     * Key index 1 is BPK[1] = 0x1F00, spread to the 48-bit keystream
     * ((k & 0xFF0F) << 32) + (k << 16) + k = 0x1F001F001F00, XORed MSB
     * first over the first 48 of the 49 bits. On a zero frame the result is
     * that bit pattern; the 49th bit is left clear.
     */
    const uint64_t ks = 0x1F001F001F00ull;
    char bits[49];
    std::memset(bits, 0, sizeof(bits));

    dmrCrypt_bpFrame(1, bits);
    for (unsigned j = 0; j < 48; j++)
        REQUIRE((int)bits[j] == (int)((ks >> (47 - j)) & 1u));
    REQUIRE(bits[48] == 0);
}

TEST_CASE("Motorola Basic Privacy is its own inverse", "[dmr][crypt][bp]")
{
    for (unsigned idx = 1; idx <= 255; idx++) {
        char bits[49], before[49];
        for (unsigned i = 0; i < 49; i++)
            bits[i] = (char)((i * 5 + idx) & 1);
        std::memcpy(before, bits, sizeof(bits));

        dmrCrypt_bpFrame((uint8_t)idx, bits);
        dmrCrypt_bpFrame((uint8_t)idx, bits);
        REQUIRE(std::memcmp(bits, before, sizeof(bits)) == 0);
    }
}

TEST_CASE("Motorola Basic Privacy index 0 is a no-op", "[dmr][crypt][bp]")
{
    char bits[49], before[49];
    for (unsigned i = 0; i < 49; i++)
        bits[i] = (char)(i & 1);
    std::memcpy(before, bits, sizeof(bits));

    dmrCrypt_bpFrame(0, bits);
    REQUIRE(std::memcmp(bits, before, sizeof(bits)) == 0);
}

TEST_CASE("Motorola Basic Privacy keys differ and never touch the 49th bit",
          "[dmr][crypt][bp]")
{
    char a[49], b[49];
    std::memset(a, 0, sizeof(a));
    std::memset(b, 0, sizeof(b));
    dmrCrypt_bpFrame(1, a);
    dmrCrypt_bpFrame(2, b);
    REQUIRE(std::memcmp(a, b, sizeof(a)) != 0);

    char bits[49];
    std::memset(bits, 0, sizeof(bits));
    bits[48] = 1;
    dmrCrypt_bpFrame(200, bits);
    REQUIRE(bits[48] == 1);
}
