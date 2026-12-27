/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* AM receive: the gain kept by core/am_agc.h, and the widths */

#include <catch2/catch_test_macros.hpp>
#include <string.h>
#include "core/airband.h"
#include "core/am_agc.h"
#include "core/fm_width.h"

/* What the chip reads of a signal, with the gain in use: its floor, -160 */
static int32_t chip(const struct amAgc &a, int32_t dbm)
{
    int32_t v = dbm + amAgcGains[a.at].db - amAgcGains[0].db;
    return v < -160 ? -160 : v;
}

TEST_CASE("AM gains go down in steps smaller than the room", "[am]")
{
    static const int lnaShort[] = { -28, -24, -19, 0 };
    static const int lna[] = { -24, -19, -14, -9, -6, -4, -2, 0 };
    static const int mixer[] = { -8, -6, -3, 0 };
    static const int pga[] = { -33, -27, -21, -15, -9, -6, -3, 0 };
    for (size_t i = 0; i < AM_AGC_GAINS; i++) {
        uint16_t r = amAgcGains[i].reg;
        CHECK(amAgcGains[i].db == lnaShort[(r >> 8) & 3] + lna[(r >> 5) & 7]
                                      + mixer[(r >> 3) & 3] + pga[r & 7]);
        if (i > 0) {
            int step = amAgcGains[i - 1].db - amAgcGains[i].db;
            CHECK(step > 0);
            CHECK(step <= AM_AGC_ROOM_DB);
        }
    }
}

TEST_CASE("AM gain: strength is right at any gain, and settles", "[am]")
{
    for (int dbm = -125; dbm <= -20; dbm++) {
        struct amAgc a;
        amAgc_start(&a);
        int64_t t = 0;
        CHECK(amAgc_step(&a, chip(a, dbm), t) == dbm);
        /* One reading is enough to bring it under the target */
        CHECK(chip(a, dbm) <= AM_AGC_TARGET_DBM);
        uint8_t at = a.at;
        for (int i = 0; i < 100; i++) {
            t += 30;
            CHECK(amAgc_step(&a, chip(a, dbm), t) == dbm);
        }
        CHECK(a.at == at); /* No hunting */
        if (dbm <= AM_AGC_TARGET_DBM)
            CHECK(at == 0);
    }
}

TEST_CASE("AM gain comes back after a strong station, not at once", "[am]")
{
    struct amAgc a;
    amAgc_start(&a);
    amAgc_step(&a, chip(a, -40), 0);
    uint8_t loud = a.at;
    CHECK(loud > 0);
    amAgc_step(&a, chip(a, -110), 30);
    amAgc_step(&a, chip(a, -110), 30 + AM_AGC_HOLD_MS - 1);
    CHECK(a.at == loud);
    for (int64_t t = 30 + AM_AGC_HOLD_MS; t < 2500; t += 30)
        CHECK(amAgc_step(&a, chip(a, -110), t) == -110);
    CHECK(a.at == 0);
}

TEST_CASE("The widths go round and the lists' codes match", "[am]")
{
    channel_t ch;
    memset(&ch, 0, sizeof(ch));
    ch.mode = OPMODE_FM;
    const uint8_t codes[] = { 0, 1, 3, 2, 0 };
    const uint8_t filter[] = { BW_12_5, BW_25, BW_25, BW_12_5, BW_12_5 };
    for (int i = 0; i < 5; i++) {
        CHECK(fmWidth_toList(ch.am, ch.bandwidth) == codes[i]);
        CHECK(fmWidth_filter(&ch) == filter[i]);
        CHECK(fmWidth_amNarrow(&ch) == (codes[i] == 2));
        channel_t back = ch;
        fmWidth_fromList(&back, codes[i]);
        CHECK(fmWidth_toList(back.am, back.bandwidth) == codes[i]);
        CHECK(fmWidth_filter(&back) == filter[i]);
        if (i < 4) {
            CHECK(fmWidth_listNext(codes[i], 1) == codes[i + 1]);
            CHECK(fmWidth_listNext(codes[i + 1], -1) == codes[i]);
        }
        fmWidth_next(&ch);
    }
}

TEST_CASE("The air band keeps the FM width for the way out", "[am]")
{
    for (uint8_t bw : { BW_12_5, BW_25 }) {
        channel_t ch;
        memset(&ch, 0, sizeof(ch));
        ch.mode = OPMODE_FM;
        ch.bandwidth = bw;
        ch.rx_frequency = 118000000;
        airBand_follow(&ch, 117990000);
        CHECK(ch.am == 1);
        CHECK(fmWidth_filter(&ch) == BW_25);
        fmWidth_setAm(&ch, true, true);
        ch.rx_frequency = 118010000;
        airBand_follow(&ch, 118000000);
        CHECK(fmWidth_amNarrow(&ch)); /* Kept within the band */
        ch.rx_frequency = 137000000;
        airBand_follow(&ch, 136990000);
        CHECK(ch.am == 0);
        CHECK(ch.bandwidth == bw);
    }
}
