/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * FM tone scan (core/tone_scan.h), and the rtx thread's part of it
 * (core/fast_copy.c) on a pretend radio chip.
 */

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <random>
#include "core/cps.h"
#include "core/fast_copy.h"
#include "core/tone_scan.h"
#include "core/utils.h"
#include "interfaces/platform.h"

/* ---- A pretend chip ---- */

static struct {
    bool on;            /* Scanning */
    uint32_t hz;
    int starts, arms, stops;
    long long armedAt;
    rssi_t rssi;
    uint16_t ctcss;     /* What it hears, 0 for no tone */
    bool dcs;
    uint32_t codeword;
} chip;

static long long tick;

extern "C" {
void radio_fastCopyStart()
{
}
static uint32_t counted; /* What the frequency counter reads, 0 nothing */
bool radio_fastCopyFreq(uint32_t *hz)
{
    *hz = counted;
    return counted != 0;
}
void radio_fastCopyTone(uint32_t)
{
}
bool radio_fastCopyToneResult(uint16_t *)
{
    return false;
}
rssi_t radio_fastCopySweepRssi(uint32_t, bool)
{
    return -127;
}
void radio_sweepPriority(bool)
{
}
void radio_fastCopyStop()
{
    chip.on = false;
    chip.stops++;
}
void radio_toneScanArm(uint32_t hz)
{
    chip.hz = hz;
    chip.arms++;
    chip.armedAt = tick;
}
void radio_toneScanStart(uint32_t hz)
{
    chip.on = true;
    chip.starts++;
    radio_toneScanArm(hz);
}
bool radio_toneScanRead(uint16_t *ctcss, bool *dcs, uint32_t *codeword)
{
    REQUIRE(tick - chip.armedAt >= 200); /* Never the last reading again */
    *ctcss = chip.ctcss;
    *dcs = chip.dcs;
    *codeword = chip.codeword;
    return chip.dcs || chip.ctcss != 0;
}
rssi_t radio_getRssi()
{
    return chip.rssi;
}
long long getTick()
{
    return tick;
}
static const hwInfo_t hw = {};
const hwInfo_t *platform_getHwInfo()
{
    return &hw;
}
}

/* ---- Helpers ---- */

/** Hz as radio_toneScanRead() gives it: the chip's units, then 0.1 Hz */
static uint16_t reading(double hz)
{
    uint32_t reg = (uint32_t)std::lround(hz / 0.04843);
    return (uint16_t)((reg * 4843 + 5000) / 10000);
}

static uint32_t rotate(uint32_t w, int n)
{
    while (n-- > 0)
        w = (w >> 1) | ((w & 1u) << 22);
    return w;
}

/** A scan with a signal there */
static struct toneScan listening(void)
{
    struct toneScan t;
    toneScan_init(&t, 4, 0);
    REQUIRE(toneScan_rssi(&t, -80, 10));
    REQUIRE(t.r.phase == TONE_SCAN_LISTENING);
    return t;
}

static void feedTone(struct toneScan *t, double hz)
{
    toneScan_reading(t, reading(hz), false, 0);
}

/* ---- CTCSS ---- */

TEST_CASE("Every CTCSS tone up to 0.5 % off is that tone", "[tonescan]")
{
    for (int i = 0; i < CTCSS_FREQ_NUM; i++) {
        for (int off = -50; off <= 50; off++) {
            double hz = ctcss_tone[i] / 10.0 * (1 + off / 10000.0);
            INFO(ctcss_tone[i] << " off " << off / 100.0 << " %");
            REQUIRE(toneScan_ctcssIndex(reading(hz)) == i);
            struct toneScan t = listening();
            for (int k = 0; k < TONE_SCAN_AGREE_CTCSS; k++) {
                REQUIRE_FALSE(toneScan_done(&t));
                feedTone(&t, hz);
            }
            REQUIRE(t.r.phase == TONE_SCAN_CTCSS);
            REQUIRE(t.r.index == i);
        }
    }
}

TEST_CASE("No measured value is two standard tones", "[tonescan]")
{
    for (uint32_t v = 500; v <= 3000; v++) {
        int fits = 0;
        for (int i = 0; i < CTCSS_FREQ_NUM; i++) {
            uint32_t d = (v > ctcss_tone[i]) ? v - ctcss_tone[i] :
                                               ctcss_tone[i] - v;
            fits += d * 1000 <= (uint32_t)ctcss_tone[i] * TONE_SCAN_TOLERANCE;
        }
        INFO(v);
        REQUIRE(fits <= 1);
        REQUIRE((toneScan_ctcssIndex((uint16_t)v) >= 0) == (fits == 1));
    }
}

TEST_CASE("Close CTCSS neighbours, jittering readings", "[tonescan]")
{
    std::mt19937 rng(1);
    std::uniform_real_distribution<double> err(-0.005, 0.005);
    for (uint16_t tone : { 670, 693, 1655, 1679, 1773, 1799, 2503, 2541 }) {
        for (int run = 0; run < 200; run++) {
            struct toneScan t = listening();
            for (int k = 0; k < TONE_SCAN_AGREE_CTCSS; k++)
                feedTone(&t, tone / 10.0 * (1 + err(rng)));
            INFO(tone);
            REQUIRE(t.r.phase == TONE_SCAN_CTCSS);
            REQUIRE(ctcss_tone[t.r.index] == tone);
        }
    }
}

TEST_CASE("One wrong reading among the CTCSS ones", "[tonescan]")
{
    struct toneScan t = listening();
    feedTone(&t, 100.0);
    feedTone(&t, 100.1);
    feedTone(&t, 134.4); /* e.g. a turn off tone */
    feedTone(&t, 99.9);
    REQUIRE_FALSE(toneScan_done(&t));
    feedTone(&t, 100.0);
    REQUIRE(t.r.phase == TONE_SCAN_CTCSS);
    REQUIRE(ctcss_tone[t.r.index] == 1000);
    REQUIRE(t.r.tone == 1000);
}

TEST_CASE("A steady tone in no list is given as measured", "[tonescan]")
{
    for (double hz : { 60.0, 68.1, 105.3, 144.0, 270.0 }) {
        struct toneScan t = listening();
        for (int k = 0; k < TONE_SCAN_AGREE_CTCSS; k++)
            feedTone(&t, hz);
        INFO(hz);
        REQUIRE(t.r.phase == TONE_SCAN_ODD);
        REQUIRE(std::abs(t.r.tone - hz * 10) <= 1.0);
    }
}

TEST_CASE("Noise is no tone", "[tonescan]")
{
    std::mt19937 rng(2);
    std::uniform_real_distribution<double> any(0.0, 396.0);
    std::uniform_int_distribution<uint32_t> word(0, 0x7fffff);
    const int readings = TONE_SCAN_LISTEN_MS / 210;
    int wrong = 0;
    for (int run = 0; run < 5000; run++) {
        struct toneScan t = listening();
        for (int k = 0; k < readings; k++)
            toneScan_reading(&t, reading(any(rng)), k & 1, word(rng));
        wrong += toneScan_done(&t);
    }
    INFO(wrong << " of 5000");
    REQUIRE(wrong <= 5); /* 0.1 % */
}

/* ---- DCS ---- */

TEST_CASE("Every DCS code, both polarities, from any bit on", "[tonescan]")
{
    for (int i = 0; i < DCS_CODE_NUM; i++) {
        for (int inv = 0; inv < 2; inv++) {
            uint32_t cw = dcsCodeWord(dcs_code[i], inv != 0);
            /* Inverted: the normal code that is the same on air */
            int want = inv ? toneScan_dcsAlias(dcs_code[i]) : dcs_code[i];
            REQUIRE(want >= 0);
            for (int rot = 0; rot < 23; rot++) {
                struct toneScan t = listening();
                for (int k = 0; k < TONE_SCAN_AGREE_DCS; k++) {
                    REQUIRE_FALSE(toneScan_done(&t));
                    toneScan_reading(&t, 0, true, rotate(cw, rot + 7 * k));
                }
                INFO(dcs_code[i] << " inv " << inv << " rot " << rot);
                REQUIRE(t.r.phase == TONE_SCAN_DCS);
                REQUIRE(dcs_code[t.r.index] == want);
            }
            /* And it really is the same on air */
            uint32_t same = dcsCodeWord((uint16_t)want, false);
            bool found = false;
            for (int rot = 0; rot < 23; rot++)
                found = found || rotate(cw, rot) == same;
            REQUIRE(found);
        }
    }
    REQUIRE(toneScan_dcsAlias(0023) == 0047);
    REQUIRE(toneScan_dcsAlias(0047) == 0023);
}

TEST_CASE("Codewords that are no code do not count", "[tonescan]")
{
    struct toneScan t = listening();
    uint32_t bad = dcsCodeWord(0023, false) ^ 1u;
    for (int k = 0; k < 20; k++)
        toneScan_reading(&t, 0, true, bad);
    REQUIRE_FALSE(toneScan_done(&t));
    /* The tone read beside one does */
    for (int k = 0; k < TONE_SCAN_AGREE_CTCSS; k++)
        toneScan_reading(&t, 885, true, bad);
    REQUIRE(t.r.phase == TONE_SCAN_CTCSS);
}

/* ---- Signal ---- */

TEST_CASE("A signal lost starts over, a fade does not", "[tonescan]")
{
    struct toneScan t = listening();
    feedTone(&t, 100.0);
    feedTone(&t, 100.0);
    feedTone(&t, 100.0);
    toneScan_rssi(&t, -120, 100);
    toneScan_rssi(&t, -120, 300);
    feedTone(&t, 100.0); /* Not while faded */
    REQUIRE(t.r.phase == TONE_SCAN_LISTENING);
    toneScan_rssi(&t, -120, 600);
    REQUIRE(t.r.phase == TONE_SCAN_WAITING);
    REQUIRE(toneScan_rssi(&t, -80, 700));
    feedTone(&t, 100.0);
    REQUIRE_FALSE(toneScan_done(&t)); /* The three before are gone */
}

TEST_CASE("No tone and no signal", "[tonescan]")
{
    struct toneScan t = listening();
    toneScan_rssi(&t, -80, 10 + TONE_SCAN_LISTEN_MS / 2);
    REQUIRE(t.r.percent == 50);
    toneScan_rssi(&t, -80, 10 + TONE_SCAN_LISTEN_MS);
    REQUIRE(t.r.phase == TONE_SCAN_NO_TONE);

    toneScan_init(&t, 0, 0); /* Squelch off: noise is not a signal */
    toneScan_rssi(&t, -118, TONE_SCAN_WAIT_MS - 1);
    REQUIRE(t.r.phase == TONE_SCAN_WAITING);
    toneScan_rssi(&t, -118, TONE_SCAN_WAIT_MS);
    REQUIRE(t.r.phase == TONE_SCAN_NO_SIGNAL);
}

/* ---- On the pretend chip ---- */

static void run(int ms)
{
    for (int i = 0; i < ms; i += 10) {
        tick += 10;
        REQUIRE(fastCopy_run(tick));
    }
}

TEST_CASE("The scan on the chip, and every way out", "[tonescan]")
{
    struct toneScanResult r;
    tick = 1000;
    chip = {};
    chip.rssi = -120;
    fastCopy_startTone(462562500, 4);
    fastCopy_getTone(&r);
    REQUIRE(r.phase == TONE_SCAN_WAITING);
    run(5000);
    fastCopy_getTone(&r);
    REQUIRE(r.phase == TONE_SCAN_WAITING);
    REQUIRE(chip.starts == 1);
    REQUIRE(chip.hz == 462562500);

    chip.rssi = -80;
    chip.ctcss = 1000;
    run(1500);
    fastCopy_getTone(&r);
    REQUIRE(r.phase == TONE_SCAN_CTCSS);
    REQUIRE(ctcss_tone[r.index] == 1000);

    /* Stopped by the UI: the radio is given back */
    fastCopy_stop();
    REQUIRE_FALSE(fastCopy_run(tick += 10));
    REQUIRE(chip.stops == 1);
    REQUIRE_FALSE(chip.on);
    REQUIRE_FALSE(fastCopy_run(tick += 10));
    REQUIRE(chip.stops == 1);

    /* Again: not the last result, and the new station's code */
    chip.ctcss = 0;
    chip.dcs = true;
    chip.codeword = rotate(dcsCodeWord(0754, false), 5);
    fastCopy_startTone(146520000, 4);
    fastCopy_getTone(&r);
    REQUIRE(r.phase == TONE_SCAN_WAITING);
    run(1500);
    fastCopy_getTone(&r);
    REQUIRE(r.phase == TONE_SCAN_DCS);
    REQUIRE(dcs_code[r.index] == 0754);

    /* The mode left with it on */
    fastCopy_halt();
    REQUIRE(chip.stops == 2);
    fastCopy_halt();
    REQUIRE(chip.stops == 2);
    fastCopy_stop();
    REQUIRE_FALSE(fastCopy_run(tick += 10));
    REQUIRE(chip.stops == 2);

    /* A signal without a tone */
    chip.dcs = false;
    fastCopy_startTone(146520000, 4);
    run(TONE_SCAN_LISTEN_MS + 500);
    fastCopy_getTone(&r);
    REQUIRE(r.phase == TONE_SCAN_NO_TONE);
    fastCopy_stop();
    fastCopy_run(tick += 10);
}

TEST_CASE("Fast copy takes a frequency in the range chosen only", "[fastcopy]")
{
    struct fastCopyResult r;
    auto read = [&](uint32_t hz) {
        counted = hz;
        fastCopy_start(OPMODE_NXDN);
        run(3000);
        fastCopy_get(&r);
        fastCopy_stop();
        fastCopy_run(tick += 10);
        return r.state == FAST_COPY_FOUND;
    };

    REQUIRE(read(155000000));
    REQUIRE(r.hz == 155000000);

    fastCopy_setRange(440000000, 450000000, false);
    REQUIRE_FALSE(read(155000000));
    REQUIRE_FALSE(read(450010000));
    REQUIRE(read(446006250));
    /* 4FSK is read a little off */
    REQUIRE(read(450002000));

    fastCopy_setRange(18000000, 600000000, true);
    REQUIRE(read(155000000));
    fastCopy_setRange(0, 0, false);
    REQUIRE(read(155000000));
    counted = 0;
}
