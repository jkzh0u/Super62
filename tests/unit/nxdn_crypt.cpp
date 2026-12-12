/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include "protocols/NXDN/NxdnCrypt.h"

namespace
{

/*
 * NXDN TS 1-D v1.3, 7.2.2.1: the standard key-1 keystream, as the UDCH
 * worked example. Consecutive voice-frame positions take consecutive 49-bit
 * slices of one continuous keystream. Scrambling a zero payload must give
 * these keystream bits exactly: this checks the seed, the LFSR taps and the
 * per-position offset, not merely that XOR undoes itself. Vector taken from
 * RadioFoundry's clean-room scrambler test (MIT), itself from the spec.
 */
const unsigned char kPlain[20] = { 'A', 'B', 'C', 'D', 'E', 'F', 'G',
                                   'H', 'I', 'J', 'K', 'L', 'M', 'N',
                                   'O', 'P', 'Q', 'R', 'S', 'T' };
const unsigned char kScrambled[20] = { 0xc1, 0x43, 0x43, 0x42, 0x45, 0x52, 0x47,
                                       0x30, 0x48, 0x5a, 0x4d, 0x2c, 0x58, 0x0e,
                                       0x30, 0xd1, 0x50, 0x54, 0x55, 0x40 };

int keystreamBit(unsigned bit)
{
    return (kPlain[bit / 8] ^ kScrambled[bit / 8]) >> (7 - bit % 8) & 1;
}

} // namespace

TEST_CASE("NXDN scrambler matches the NXDN TS 1-D key-1 vector",
          "[nxdn][crypt]")
{
    const unsigned totalBits = 8 * sizeof(kScrambled); /* 160 */
    for (unsigned pos = 0; pos * 49u < totalBits; pos++) {
        char bits[49];
        std::memset(bits, 0, sizeof(bits));
        nxdnCrypt_frame(1, pos, bits);
        for (unsigned i = 0; i < 49; i++) {
            unsigned bit = pos * 49u + i;
            if (bit >= totalBits)
                break;
            REQUIRE((int)bits[i] == keystreamBit(bit));
        }
    }
}

TEST_CASE("NXDN scrambler is its own inverse", "[nxdn][crypt]")
{
    for (unsigned pos = 0; pos <= 15; pos++) {
        char bits[49], before[49];
        for (unsigned i = 0; i < 49; i++)
            bits[i] = (char)((i * 7 + pos) & 1);
        std::memcpy(before, bits, sizeof(bits));

        nxdnCrypt_frame(12345, pos, bits);
        REQUIRE(std::memcmp(bits, before, sizeof(bits)) != 0); /* changed */
        nxdnCrypt_frame(12345, pos, bits);
        REQUIRE(std::memcmp(bits, before, sizeof(bits)) == 0); /* restored */
    }
}

TEST_CASE("NXDN scrambler leaves the frame untouched for an unusable key",
          "[nxdn][crypt]")
{
    char bits[49], before[49];
    std::memset(bits, 0x5a & 1, sizeof(bits));
    for (unsigned i = 0; i < 49; i++)
        bits[i] = (char)((0x5a >> (i % 8)) & 1);
    std::memcpy(before, bits, sizeof(bits));

    nxdnCrypt_frame(0, 0, bits);      /* key 0 */
    nxdnCrypt_frame(0x8000, 0, bits); /* key out of range */
    nxdnCrypt_frame(1, 16, bits);     /* position out of range */
    REQUIRE(std::memcmp(bits, before, sizeof(bits)) == 0);
}

TEST_CASE("NXDN scrambler key parsing", "[nxdn][crypt]")
{
    uint16_t k = 0xffff;
    REQUIRE(nxdnCrypt_parseKey("32767", &k));
    REQUIRE(k == 32767);
    REQUIRE(nxdnCrypt_parseKey("0x1a2b", &k));
    REQUIRE(k == 0x1a2b);
    REQUIRE(nxdnCrypt_parseKey("0", &k));
    REQUIRE(k == 0);

    REQUIRE_FALSE(nxdnCrypt_parseKey("32768", &k)); /* over range */
    REQUIRE_FALSE(nxdnCrypt_parseKey("0x8000", &k));
    REQUIRE_FALSE(nxdnCrypt_parseKey("", &k));
    REQUIRE_FALSE(nxdnCrypt_parseKey("12z", &k));
    REQUIRE_FALSE(nxdnCrypt_parseKey("0x", &k));
}
