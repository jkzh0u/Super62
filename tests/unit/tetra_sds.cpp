/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstring>
#include "protocols/TETRA/TetraSds.h"

/* A simple text message: made-up header bytes, then the text */
static struct tetra_sds_text textOf(const uint8_t *bytes, size_t n)
{
    struct tetra_sds_text t;
    memset(&t, 0, sizeof(t));
    t.protocol_id = TETRA_PID_SIMPLE_TEXT;
    t.coding = 0x01; /* ISO 8859-1 */
    t.data = bytes;
    t.start = 0;
    t.nbits = (uint16_t)(8 * n);
    return t;
}

TEST_CASE("TETRA dispatch pings are not text messages", "[tetra][sds]")
{
    /* A header with bytes that are not printable, then one byte */
    const uint8_t ping[] = { 0x00, 0x40, 0x02, 0x00, 0x11, 0x22, '$' };
    struct tetra_sds_text t = textOf(ping, sizeof(ping));
    REQUIRE(tetraSds_skipHeader(&t, nullptr));
    REQUIRE(t.nbits == 8);
    REQUIRE(tetraSds_octet(&t, 0) == '$');
    REQUIRE_FALSE(tetraSds_isText("$", true));
    REQUIRE_FALSE(tetraSds_isText(" Z ", true));

    /* The same header before words: a message */
    REQUIRE(tetraSds_isText("All buses hold", true));
    REQUIRE(tetraSds_isText("OK!", true));
}

TEST_CASE("TETRA texts without a header", "[tetra][sds]")
{
    const uint8_t plain[] = { 'H', 'i', ' ', 't', 'h', 'e', 'r', 'e' };
    struct tetra_sds_text t = textOf(plain, sizeof(plain));
    REQUIRE_FALSE(tetraSds_skipHeader(&t, nullptr));
    REQUIRE(t.nbits == 64);

    REQUIRE(tetraSds_isText("Y", false));
    REQUIRE(tetraSds_isText("line 1\nline 2", false));
    REQUIRE_FALSE(tetraSds_isText("", false));
    REQUIRE_FALSE(tetraSds_isText("   ", false));
    REQUIRE_FALSE(tetraSds_isText("a\x01"
                                  "b",
                                  false));
}
