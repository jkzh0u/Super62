/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include "protocols/DMR/DmrCrypt.h"

namespace {

/* A frame of 49 bits as text, '0' and '1' */
std::string text(const char bits[49])
{
    std::string s;
    for (int i = 0; i < 49; i++)
        s += (char)('0' + (bits[i] & 1));
    return s;
}

/* The keystream of a frame: the key applied to a frame of zeros */
std::string keystream(const uint8_t *key, unsigned len, unsigned frame)
{
    char bits[49];
    std::memset(bits, 0, sizeof(bits));
    REQUIRE(dmrCrypt_hbpFrame(key, len, frame, false, bits));
    return text(bits);
}

const uint8_t key40[5] = { 0x01, 0x23, 0x45, 0x67, 0x89 };
const uint8_t key128[16] = { 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
                             0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f };
uint8_t key256[32];
uint8_t keyDead[5] = { 0xde, 0xad, 0xbe, 0xef, 0x01 };

void fill256()
{
    for (int i = 0; i < 32; i++)
        key256[i] = (uint8_t)(0xa0 + i);
}

} // namespace

/*
 * Known answers. The 40-bit vectors for key 0123456789 are DSD-neo's own
 * (tests/core/test_core_hytera_bp_silence.c: frame 1 and the clamped frame
 * 17 on a zero frame). The others were computed by running DSD-FME's
 * "Hytera BP" loop (src/dsd_mbe.c) literally: K1..K4 the key as 64-bit
 * big-endian words (K1 shifted left 24 for a 40-bit key), T_Key their bits
 * most significant first, pN the T_Key bits repeated with period 40, 128 or
 * 256 over 882 bits, frame f XORed with pN[49 f .. 49 f + 48].
 */
TEST_CASE("Hytera BP 40-bit keystream matches DSD-FME and DSD-neo",
          "[dmr][crypt][hbp]")
{
    REQUIRE(keystream(key40, 5, 1)
            == "0100011010001010110011110001001000000010010001101");
    REQUIRE(keystream(key40, 5, 17)
            == "0001001000000010010001101000101011001111000100100");
    /* Frame 0 is the key bits themselves, repeated */
    REQUIRE(keystream(key40, 5, 0)
            == "0000000100100011010001010110011110001001000000010");
    REQUIRE(keystream(keyDead, 5, 0)
            == "1101111010101101101111101110111100000001110111101");
    REQUIRE(keystream(keyDead, 5, 16)
            == "1110111100000001110111101010110110111110111011110");
    /* Above 17 is 17 */
    REQUIRE(keystream(key40, 5, 99) == keystream(key40, 5, 17));
}

TEST_CASE("Hytera BP 128-bit and 256-bit keystreams match DSD-FME",
          "[dmr][crypt][hbp]")
{
    fill256();
    REQUIRE(keystream(key128, 16, 5)
            == "1100001111100010000000100010001001000010011000101");
    REQUIRE(keystream(key128, 16, 17)
            == "0011000000110010001101000011011000111000001110100");
    REQUIRE(keystream(key256, 32, 2)
            == "1011001010110110101110101011111011000010110001101");
    REQUIRE(keystream(key256, 32, 17)
            == "0101000101010011010101010101011101011001010110110");
}

TEST_CASE("Hytera BP round trip for every key length", "[dmr][crypt][hbp]")
{
    fill256();
    const struct {
        const uint8_t *key;
        unsigned len;
    } keys[] = { { key40, 5 }, { key128, 16 }, { key256, 32 } };

    for (const auto &k : keys) {
        for (unsigned f = 0; f < DMR_CRYPT_FRAMES; f++) {
            char bits[49], before[49];
            for (unsigned i = 0; i < 49; i++)
                bits[i] = (char)((i * 7 + f * 3 + k.len) % 5 < 2);
            std::memcpy(before, bits, sizeof(bits));

            REQUIRE(dmrCrypt_hbpFrame(k.key, k.len, f, false, bits));
            REQUIRE(std::memcmp(bits, before, sizeof(bits)) != 0);
            REQUIRE(dmrCrypt_hbpFrame(k.key, k.len, f, false, bits));
            REQUIRE(std::memcmp(bits, before, sizeof(bits)) == 0);
        }
    }
}

TEST_CASE("Hytera BP different keys give different frames",
          "[dmr][crypt][hbp]")
{
    REQUIRE(keystream(key40, 5, 3) != keystream(keyDead, 5, 3));
    REQUIRE(keystream(key40, 5, 2) != keystream(key40, 5, 3));
}

TEST_CASE("Hytera BP leaves an unencrypted call untouched",
          "[dmr][crypt][hbp]")
{
    char bits[49], before[49];
    for (unsigned i = 0; i < 49; i++)
        bits[i] = (char)((i * 3) & 1);
    std::memcpy(before, bits, sizeof(bits));

    /* No key, or a length that is no Hytera key: nothing changed */
    REQUIRE_FALSE(dmrCrypt_hbpFrame(NULL, 5, 0, false, bits));
    REQUIRE_FALSE(dmrCrypt_hbpFrame(key40, 0, 0, false, bits));
    REQUIRE_FALSE(dmrCrypt_hbpFrame(key40, 10, 0, false, bits));
    REQUIRE(std::memcmp(bits, before, sizeof(bits)) == 0);
    REQUIRE_FALSE(dmrCrypt_hbpKeyLen(0));
    REQUIRE_FALSE(dmrCrypt_hbpKeyLen(10));
    REQUIRE(dmrCrypt_hbpKeyLen(5));
    REQUIRE(dmrCrypt_hbpKeyLen(16));
    REQUIRE(dmrCrypt_hbpKeyLen(32));
}

TEST_CASE("Hytera BP receive leaves AMBE+2 silence alone",
          "[dmr][crypt][hbp]")
{
    /* The default silence vector, 56 bits, first 49 compared */
    const uint64_t silence = 0xF801A99F8CE080ull;
    char bits[49], before[49];
    for (unsigned i = 0; i < 49; i++)
        bits[i] = (char)((silence >> (55 - i)) & 1u);
    std::memcpy(before, bits, sizeof(bits));

    REQUIRE_FALSE(dmrCrypt_hbpFrame(key40, 5, 4, true, bits));
    REQUIRE(std::memcmp(bits, before, sizeof(bits)) == 0);

    /* Sending encrypts it all the same, and a frame that is not silence is
     * decrypted */
    REQUIRE(dmrCrypt_hbpFrame(key40, 5, 4, false, bits));
    REQUIRE(std::memcmp(bits, before, sizeof(bits)) != 0);
    bits[48] ^= 1; /* a silence frame with one bit changed is speech */
    char speech[49];
    std::memcpy(speech, bits, sizeof(bits));
    REQUIRE(dmrCrypt_hbpFrame(key40, 5, 4, true, speech));
    REQUIRE(std::memcmp(speech, bits, sizeof(bits)) != 0);
}

TEST_CASE("Hytera BP key text is 10, 32 or 64 hex digits",
          "[dmr][crypt][hbp]")
{
    uint8_t key[DMR_CRYPT_HBP_MAX_BYTES], len = 0;

    REQUIRE(dmrCrypt_parseHbpKey("0123456789", key, &len));
    REQUIRE(len == 5);
    REQUIRE(std::memcmp(key, key40, 5) == 0);

    REQUIRE(dmrCrypt_parseHbpKey("101112131415161718191A1B1C1D1E1F", key,
                                 &len));
    REQUIRE(len == 16);
    REQUIRE(std::memcmp(key, key128, 16) == 0);

    fill256();
    char hex[65];
    for (int i = 0; i < 32; i++)
        std::snprintf(hex + 2 * i, 3, "%02x", key256[i]);
    REQUIRE(dmrCrypt_parseHbpKey(hex, key, &len));
    REQUIRE(len == 32);
    REQUIRE(std::memcmp(key, key256, 32) == 0);

    REQUIRE_FALSE(dmrCrypt_parseHbpKey("", key, &len));
    REQUIRE_FALSE(dmrCrypt_parseHbpKey("012345678", key, &len));
    REQUIRE_FALSE(dmrCrypt_parseHbpKey("012345678g", key, &len));
    REQUIRE_FALSE(dmrCrypt_parseHbpKey("0123456789ab", key, &len));
}
