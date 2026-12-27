/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * A list channel's edits (core/chedits.h): AM is kept, and an edit stored
 * before AM was kept leaves the list's.
 */

#include <catch2/catch_test_macros.hpp>
#include <string.h>
#include "core/chedits.h"
#include "core/fm_width.h"
#include "core/nvmem_access.h"
#include "rtx/rtx.h"

static uint8_t stored[256];
static size_t storedLen;
static long long tick = 100000;

extern "C" {
int nvm_read(const uint32_t, const uint32_t, uint32_t, void *data,
             size_t len)
{
    if (storedLen == 0)
        return -1;
    memcpy(data, stored, len);
    return 0;
}
int nvm_write(const uint32_t, const uint32_t, uint32_t, const void *data,
              size_t len)
{
    memcpy(stored, data, len);
    storedLen = len;
    return 0;
}
long long getTick()
{
    return tick;
}
}

static channel_t fmChannel(bool am)
{
    channel_t ch;
    memset(&ch, 0, sizeof(ch));
    ch.mode = OPMODE_FM;
    ch.bandwidth = BW_25;
    ch.power = 5000;
    ch.rx_frequency = ch.tx_frequency = 145000000;
    ch.am = am ? 1 : 0;
    return ch;
}

TEST_CASE("AM set on a list channel is kept over a restart", "[chedits]")
{
    storedLen = 0;
    chedits_init();
    for (bool listAm : { false, true }) {
        INFO("the list says AM: " << listAm);
        channel_t base = fmChannel(listAm), ch = fmChannel(!listAm);
        chedits_note(3, &base, &ch);
        tick += 100000;
        chedits_task();
        REQUIRE(storedLen > 0);
        chedits_init();
        channel_t loaded = base;
        chedits_apply(3, &loaded);
        REQUIRE(loaded.am == ch.am);
        uint8_t bw = listAm ? 3 : 1, rt, tt, tf;
        REQUIRE(chedits_peek(3, base.rx_frequency, &bw, &rt, &tt, &tf));
        REQUIRE(bw == (listAm ? 1 : 3));
        // Back to the list's: forgotten
        chedits_note(3, &base, &base);
        REQUIRE_FALSE(chedits_peek(3, base.rx_frequency, &bw, &rt, &tt, &tf));
    }
}

TEST_CASE("An edit from before AM was kept leaves the list's AM", "[chedits]")
{
    storedLen = 0;
    chedits_init();
    channel_t base = fmChannel(true), ch = fmChannel(true);
    ch.power = 1000;
    chedits_note(3, &base, &ch);
    tick += 100000;
    chedits_task();
    // The first edit's flags, as older firmware wrote them
    stored[4 + 2] &= 0x7f;
    stored[4 + 3] = 0;
    chedits_init();
    channel_t loaded = base;
    chedits_apply(3, &loaded);
    REQUIRE(loaded.power == 1000);
    REQUIRE(loaded.am == 1);
    uint8_t bw = 3, rt, tt, tf;
    REQUIRE(chedits_peek(3, base.rx_frequency, &bw, &rt, &tt, &tf));
    REQUIRE(bw == 3);
}

TEST_CASE("AM narrow is kept in a list channel's edit", "[chedits]")
{
    storedLen = 0;
    chedits_init();
    channel_t base = fmChannel(false), ch = base;
    fmWidth_setAm(&ch, true, true);
    chedits_note(3, &base, &ch);
    channel_t back = base;
    chedits_apply(3, &back);
    CHECK(fmWidth_amNarrow(&back));
    uint8_t bw = 1, rt = 0, tt = 0, tf = 0;
    CHECK(chedits_peek(3, base.rx_frequency, &bw, &rt, &tt, &tf));
    CHECK(bw == 2);
}
