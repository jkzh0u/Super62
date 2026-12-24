/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Codec2's memory pool (core/codec2_pool.h), with the block sizes Codec2
 * asks for at 3200 bit/s, and one codec at a time.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstring>
#include <vector>

#include "hwconfig.h"
#define CONFIG_CODEC2_POOL_SECTION ".bss.codec2_pool"
#include "../../openrtx/src/core/codec2_pool.c"

static const size_t STATE[] = { 4480, 640,  640,  1280, 1280, 4360,
                                5408, 5408, 1768, 4360, 1684 };
static const size_t SCRATCH = 4096;

TEST_CASE("Codec2's state and its block a frame fit the pool")
{
    for (int round = 0; round < 3; round++) {
        std::vector<uint8_t *> blocks;
        for (size_t i = 0; i < 11; i++) {
            auto *p = (uint8_t *)codec2Pool_malloc(STATE[i]);
            REQUIRE(p != nullptr);
            REQUIRE((uintptr_t)p % 8 == 0);
            memset(p, (int)i + 1, STATE[i]);
            blocks.push_back(p);
        }
        for (int frame = 0; frame < 1000; frame++) {
            void *p = codec2Pool_malloc(SCRATCH);
            REQUIRE(p != nullptr);
            memset(p, 0xff, SCRATCH);
            codec2Pool_free(p);
        }
        for (size_t i = 0; i < 11; i++) {
            REQUIRE(blocks[i][0] == i + 1);
            REQUIRE(blocks[i][STATE[i] - 1] == i + 1);
        }
        /* Freed in any order, all of it is there again */
        for (auto *p : blocks)
            codec2Pool_free(p);
        void *all = codec2Pool_malloc(CODEC2_POOL_SIZE - 8);
        REQUIRE(all != nullptr);
        REQUIRE(codec2Pool_malloc(1) == nullptr);
        codec2Pool_free(all);
    }
    REQUIRE(codec2Pool_malloc(CODEC2_POOL_SIZE) == nullptr);
    REQUIRE(codec2Pool_calloc(SIZE_MAX, 2) == nullptr);
}

TEST_CASE("One Codec2 at a time")
{
    struct CODEC2 *first = codec2Pool_open(0);
    REQUIRE(first != nullptr);
    REQUIRE(codec2Pool_open(0) == nullptr);
    REQUIRE(codec2Pool_open(12) == nullptr);
    codec2Pool_close(first);
    struct CODEC2 *second = codec2Pool_open(0);
    REQUIRE(second != nullptr);
    codec2Pool_close(second);
    codec2Pool_close(nullptr);
}
