/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * P25 AES on a coded IMBE frame (P25Voice.h): the cipher is on the 88 bits
 * under the FEC, as a receiver decodes before it decrypts.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <mbelib-neo/mbelib.h>
#include <random>
#include "protocols/P25/P25Voice.h"

TEST_CASE("P25 AES covers the voice bits under the FEC", "[p25][crypt]")
{
    static const uint8_t len[8] = { 23, 23, 23, 23, 15, 15, 15, 7 };
    static const uint8_t key[32] = { 1, 2, 3 };
    uint8_t ks[P25_CRYPT_OCTETS];
    p25Crypt_keystream(key, sizeof(key), 0x123456789abcdef0ULL, ks);
    std::mt19937 rng(5);

    for (unsigned frame = 0; frame < 18; frame++) {
        char clear[88], fr[8][23] = {};
        for (char &b : clear)
            b = rng() & 1;
        mbe_encodeImbe7200x4400Frame(clear, fr);
        uint8_t bits[P25_IMBE_BITS];
        unsigned k = 0;
        for (unsigned i = 0; i < 8; i++)
            for (unsigned j = 0; j < len[i]; j++, k++)
                bits[k] = fr[i][len[i] - 1 - j];

        p25Voice_crypt(bits, ks, frame);

        /* As received: the FEC, then the keystream */
        k = 0;
        for (unsigned i = 0; i < 8; i++)
            for (unsigned j = 0; j < len[i]; j++, k++)
                fr[i][len[i] - 1 - j] = bits[k];
        char got[88];
        mbe_process_result result;
        mbe_decodeImbe7200x4400Frame(fr, got, &result);
        REQUIRE(result.total_errors == 0);
        REQUIRE(memcmp(got, clear, sizeof(got)) != 0);
        p25Crypt_applyFrame(ks, frame, (uint8_t *)got);
        REQUIRE(memcmp(got, clear, sizeof(got)) == 0);
    }
}
