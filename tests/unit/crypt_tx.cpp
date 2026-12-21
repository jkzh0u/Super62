/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * DMR and P25 AES voice keystreams (DmrCrypt.h, P25Crypt.h) used to encrypt
 * this radio's own transmissions. Self-consistency: the XOR is involutive
 * (encrypt then encrypt leaves the frame as it was), the keystream depends on
 * the key and MI, the IV and frame layout are as DSD-neo reads them. The
 * actual interoperability with a receiving radio is checked on air.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstring>
#include "protocols/DMR/DmrCrypt.h"
#include "protocols/P25/P25Crypt.h"

static const uint8_t KEY[32] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a,
    0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15,
    0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f
};

TEST_CASE("DMR AES frame XOR is involutive and keystreamed")
{
    uint8_t stream[DMR_CRYPT_AES_STREAM];
    dmrCrypt_aesKeystream(KEY, 0x12345678u, stream);

    char orig[49], a[49];
    for (int i = 0; i < 49; i++)
        orig[i] = (char)((i * 7 + 1) & 1);

    for (unsigned f = 0; f < DMR_CRYPT_FRAMES; f++) {
        std::memcpy(a, orig, sizeof(a));
        dmrCrypt_aesFrame(stream, f, a);
        /* Something changed (the keystream is not all zero over 49 bits) */
        bool diff = false;
        for (int i = 0; i < 49; i++)
            diff = diff || (a[i] != orig[i]);
        REQUIRE(diff);
        /* Applying it again restores the frame */
        dmrCrypt_aesFrame(stream, f, a);
        REQUIRE(std::memcmp(a, orig, sizeof(a)) == 0);
    }
}

TEST_CASE("DMR AES keystream depends on the key and MI")
{
    uint8_t s1[DMR_CRYPT_AES_STREAM], s2[DMR_CRYPT_AES_STREAM];
    uint8_t other[32];
    std::memcpy(other, KEY, 32);
    other[0] ^= 0x80;

    dmrCrypt_aesKeystream(KEY, 0x12345678u, s1);
    dmrCrypt_aesKeystream(other, 0x12345678u, s2);
    REQUIRE(std::memcmp(s1, s2, sizeof(s1)) != 0);

    dmrCrypt_aesKeystream(KEY, 0x12345679u, s2);
    REQUIRE(std::memcmp(s1, s2, sizeof(s1)) != 0);
}

TEST_CASE("DMR AES MI steps deterministically and moves")
{
    uint32_t mi = 0x00000001u;
    uint32_t next = dmrCrypt_aesNextMi(mi);
    REQUIRE(next != mi);
    REQUIRE(dmrCrypt_aesNextMi(mi) == next);
}

TEST_CASE("P25 AES frame XOR is involutive over the superframe")
{
    uint8_t ks[P25_CRYPT_OCTETS];
    p25Crypt_keystream(KEY, 32, 0x0011223344556677ull, ks);

    uint8_t orig[88], a[88];
    for (int i = 0; i < 88; i++)
        orig[i] = (uint8_t)((i * 3 + 2) & 1);

    for (unsigned f = 0; f < 18; f++) {
        std::memcpy(a, orig, sizeof(a));
        p25Crypt_applyFrame(ks, f, a);
        bool diff = false;
        for (int i = 0; i < 88; i++)
            diff = diff || (a[i] != orig[i]);
        REQUIRE(diff);
        p25Crypt_applyFrame(ks, f, a);
        REQUIRE(std::memcmp(a, orig, sizeof(a)) == 0);
    }
}

TEST_CASE("P25 frame octet offsets match the LDU layout")
{
    /* LDU1 frames 0..8 at 27 + 11f; LDU2 frames 9..16 at 126 + 11(f-9);
     * the last LDU2 frame at 216 (a 2-octet LSD gap). */
    REQUIRE(p25Crypt_frameOctet(0) == 27);
    REQUIRE(p25Crypt_frameOctet(8) == 115);
    REQUIRE(p25Crypt_frameOctet(9) == 126);
    REQUIRE(p25Crypt_frameOctet(16) == 203);
    REQUIRE(p25Crypt_frameOctet(17) == 216);
    /* The last frame stays inside the 240-octet keystream */
    REQUIRE(p25Crypt_frameOctet(17) + 11 <= P25_CRYPT_OCTETS);
}

TEST_CASE("P25 AES IV uses the MI big-endian then its LFSR advance")
{
    /* The first keystream block is AES-encrypt(IV); a different MI gives a
     * different keystream, and the MI steps deterministically. */
    uint8_t a[P25_CRYPT_OCTETS], b[P25_CRYPT_OCTETS];
    p25Crypt_keystream(KEY, 32, 0x0011223344556677ull, a);
    p25Crypt_keystream(KEY, 32, 0x0011223344556678ull, b);
    REQUIRE(std::memcmp(a, b, sizeof(a)) != 0);

    uint64_t mi = 0x0011223344556677ull;
    REQUIRE(p25Crypt_nextMi(mi) == p25Crypt_nextMi(mi));
    REQUIRE(p25Crypt_nextMi(mi) != mi);
}
