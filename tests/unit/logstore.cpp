/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <string>
#include "core/logstore.h"

static void setSector(logstoreRing &r, unsigned i, uint32_t seq,
                      uint32_t boot)
{
    r.valid[i] = true;
    r.seq[i] = seq;
    r.boot[i] = boot;
}

TEST_CASE("header round trip, torn and foreign sectors", "[logstore]")
{
    uint8_t h[LOGSTORE_HDR];
    uint32_t seq = 0, boot = 0;

    logstore_hdrEncode(h, 77, 5);
    REQUIRE(logstore_hdrDecode(h, &seq, &boot));
    REQUIRE(seq == 77);
    REQUIRE(boot == 5);

    h[9] ^= 0x10; /* bit flip: CRC */
    REQUIRE_FALSE(logstore_hdrDecode(h, &seq, &boot));

    uint8_t erased[LOGSTORE_HDR];
    memset(erased, 0xff, sizeof(erased));
    REQUIRE_FALSE(logstore_hdrDecode(erased, &seq, &boot));

    /* Call data left over from before */
    uint8_t junk[LOGSTORE_HDR] = {0x54, 0x43, 0x41, 0x32, 1, 2, 3, 4,
                                  5, 6, 7, 8, 9, 10, 11, 12};
    REQUIRE_FALSE(logstore_hdrDecode(junk, &seq, &boot));
}

TEST_CASE("ring selection with wrap", "[logstore]")
{
    logstoreRing r;
    memset(&r, 0, sizeof(r));
    REQUIRE(logstore_newest(&r) == -1);
    REQUIRE(logstore_nextIndex(&r) == 0);

    /* After wrapping: sectors 0..3 hold the newest, 4..15 the oldest */
    for (unsigned i = 0; i < 16; i++)
        setSector(r, i, i < 4 ? 20 + i : 4 + i, 1);
    REQUIRE(logstore_newest(&r) == 3);
    REQUIRE(logstore_nextIndex(&r) == 4);

    uint8_t order[LOGSTORE_SECTORS];
    REQUIRE(logstore_order(&r, order) == 16);
    REQUIRE(order[0] == 4); /* seq 8 */
    REQUIRE(order[11] == 15);
    REQUIRE(order[12] == 0);
    REQUIRE(order[15] == 3);

    /* Newest at the last index: back to the first */
    memset(&r, 0, sizeof(r));
    setSector(r, 15, 9, 1);
    setSector(r, 14, 8, 1);
    REQUIRE(logstore_nextIndex(&r) == 0);

    /* An invalid (torn) sector in the middle is skipped, not newest */
    r.valid[15] = false;
    REQUIRE(logstore_newest(&r) == 14);
    REQUIRE(logstore_order(&r, order) == 1);
}

TEST_CASE("text length and continuing", "[logstore]")
{
    uint8_t text[LOGSTORE_SECTOR - LOGSTORE_HDR];
    memset(text, 0xff, sizeof(text));
    memcpy(text, "abc\ndef\n", 8);

    REQUIRE(logstore_used(text, sizeof(text)) == 8);
    REQUIRE(logstore_canContinue(text, 8));
    REQUIRE_FALSE(logstore_canContinue(text, 7)); /* not on a word */

    text[100] = 'x'; /* garbage after the end */
    REQUIRE_FALSE(logstore_canContinue(text, 8));
    text[100] = 0xff;

    /* Nearly full */
    memset(text, 'a', sizeof(text) - 100);
    uint32_t used = logstore_used(text, sizeof(text));
    REQUIRE(used == sizeof(text) - 100);
    REQUIRE_FALSE(logstore_canContinue(text, used & ~3u));
}

TEST_CASE("boot number from the session lines", "[logstore]")
{
    std::string t = "  1.0  a\n" LOGSTORE_SESSION "7 ---\n  2.0  b\n"
                    LOGSTORE_SESSION "8 ---\n  3.0  c\n";
    REQUIRE(logstore_lastBoot(t.data(), t.size(), 3) == 8);

    std::string none = "  1.0  a\n  2.0  not a " LOGSTORE_SESSION "9\n";
    REQUIRE(logstore_lastBoot(none.data(), none.size(), 3) == 3);
}

TEST_CASE("per second statistics are not kept", "[logstore]")
{
    std::string a = "  72.864  dmr 1s: sync 1\n";
    std::string b = "  72.864  dmr signal -116 dBm\n";
    REQUIRE_FALSE(logstore_keepLine(a.data(), a.size()));
    REQUIRE(logstore_keepLine(b.data(), b.size()));
}
