/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* The channels the scan passes over (core/scan_skip.h) */

#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstring>
#include <vector>
#include "core/nvmem_access.h"
#include "core/scan_skip.h"
#include "interfaces/delays.h"

static std::vector<uint8_t> stored;
static long long tick;
static int writes, failWrites;

extern "C" {
long long getTick()
{
    return tick;
}

int nvm_read(const uint32_t, const uint32_t, uint32_t, void *data, size_t len)
{
    if (stored.size() != len)
        return -1;
    memcpy(data, stored.data(), len);
    return 0;
}

int nvm_write(const uint32_t, const uint32_t, uint32_t, const void *data,
              size_t len)
{
    writes++;
    if (failWrites > 0) {
        failWrites--;
        return -1;
    }
    stored.assign((const uint8_t *)data, (const uint8_t *)data + len);
    return 0;
}
}

static channel_t chan(const char *name, uint32_t hz, uint8_t mode = 1)
{
    channel_t c;
    memset(&c, 0, sizeof(c));
    strncpy(c.name, name, sizeof(c.name) - 1);
    c.rx_frequency = hz;
    c.mode = mode;
    return c;
}

TEST_CASE("Skipped channels: toggled, stored, limited")
{
    stored.clear();
    tick = 1000;
    writes = failWrites = 0;
    scanSkip_init();

    channel_t a = chan("GMRS 1", 462562500), b = chan("GMRS 2", 462587500);
    channel_t aDmr = chan("GMRS 1", 462562500, 4);
    REQUIRE_FALSE(scanSkip_has(&a));
    REQUIRE(scanSkip_toggle(&a) == 1);
    REQUIRE(scanSkip_has(&a));
    REQUIRE_FALSE(scanSkip_has(&b));
    REQUIRE_FALSE(scanSkip_has(&aDmr));

    /* Written once, some time after the change; again later if it failed */
    failWrites = 1;
    scanSkip_task();
    REQUIRE(writes == 0);
    tick += 6000;
    scanSkip_task();
    scanSkip_task();
    REQUIRE(writes == 1);
    tick += 61000;
    scanSkip_task();
    scanSkip_task();
    REQUIRE(writes == 2);

    scanSkip_init(); /* A restart */
    REQUIRE(scanSkip_has(&a));
    REQUIRE(scanSkip_toggle(&a) == 0);
    REQUIRE(scanSkip_count() == 0);

    char name[16];
    for (int i = 0; i < SCAN_SKIP_MAX; i++) {
        snprintf(name, sizeof(name), "Ch %d", i);
        channel_t c = chan(name, 150000000);
        REQUIRE(scanSkip_toggle(&c) == 1);
    }
    REQUIRE(scanSkip_toggle(&a) == -1);
    scanSkip_clear();
    REQUIRE(scanSkip_count() == 0);
}
