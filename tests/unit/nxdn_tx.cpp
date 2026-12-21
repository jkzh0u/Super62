/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * NXDN48 transmitter against independent references, not our receiver:
 *
 * - frames: bit for bit as MMDVMHost (g4klx, NXDNLICH/SACCH/FACCH1/Layer3/
 *   CRC/Convolution and NXDNControl's scrambler) builds them for the same
 *   call. The vectors were made on the host with MMDVMHost's classes
 *   (header and TX_REL with a SACCH IDLE message, as its NXDNControl
 *   sends them); its NXDNAudio also decodes the AMBE+2 silence frame and
 *   re-encodes it to the same 72 bits.
 * - modulation: through the receive filter of NXDN TS 1-A 3.5 (root raised
 *   cosine times the inverse sinc, as MMDVM and dsd-neo receive), computed
 *   here from the formula; levels and the FSW's symbols as MMDVM's
 *   NXDN_FSW_SYMBOLS_VALUES.
 */

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstring>
#include <random>
#include <vector>
#include "protocols/NXDN/NxdnTx.h"

namespace
{

/* MMDVMHost's frames for a group call from 4321 to 77 on RAN 5, voice
 * frames carrying four AMBE+2 silence frames, scrambled, as sent */
const uint8_t refHeader[48] = {
    0xCD, 0xF5, 0x9D, 0xD7, 0xD6, 0x19, 0x03, 0x02, 0xE0, 0xA8, 0x66, 0x91,
    0xDE, 0x3E, 0x60, 0x0A, 0x8B, 0x20, 0x8E, 0xA2, 0x8A, 0x3C, 0x3C, 0xAC,
    0xB0, 0x3A, 0x33, 0xCA, 0xE9, 0xC8, 0x5C, 0x36, 0x42, 0x80, 0x21, 0x28,
    0xA6, 0x2A, 0xA2, 0x14, 0x3C, 0xA6, 0xB2, 0xB8, 0x13, 0xE2, 0x6B, 0xE2,
};
const uint8_t refVoice[4][12] = {
    /* FSW, LICH and SACCH (the first 96 bits): VCALL quarters 1/4 to 4/4 */
    { 0xCD, 0xF5, 0x9D, 0x5D, 0xFC, 0xDF, 0x22, 0x2E, 0x88, 0x23, 0x92,
      0xD8 },
    { 0xCD, 0xF5, 0x9D, 0x5D, 0xFD, 0xC0, 0xF0, 0x5F, 0x35, 0xF5, 0xF6,
      0x1D },
    { 0xCD, 0xF5, 0x9D, 0x5D, 0xF7, 0x1F, 0x52, 0x02, 0x01, 0x98, 0xA6,
      0xB4 },
    { 0xCD, 0xF5, 0x9D, 0x5D, 0xF4, 0x0D, 0xAB, 0x42, 0xB2, 0x2D, 0xC3,
      0xD2 },
};
/* The four silence VCH, scrambled: the same in each voice frame */
const uint8_t refVoiceVch[36] = {
    0x3B, 0xEA, 0xA1, 0x5A, 0xEB, 0x53, 0xAA, 0x88, 0xE9, 0xB1, 0xCA, 0x0B,
    0xF8, 0x69, 0x5B, 0x88, 0x02, 0x43, 0xB9, 0xE2, 0x83, 0xD0, 0x41, 0x5B,
    0x82, 0x00, 0xC1, 0x99, 0xCA, 0x01, 0xFA, 0xEB, 0x7B, 0xA0, 0x80, 0x69,
};
const uint8_t refEnd[48] = {
    0xCD, 0xF5, 0x9D, 0xD7, 0xD6, 0x19, 0x03, 0x02, 0xE0, 0xA8, 0x66, 0x91,
    0x9E, 0x9E, 0x20, 0x0A, 0x8B, 0x28, 0x8C, 0xA2, 0x8B, 0xBD, 0x3C, 0x2C,
    0xA0, 0x02, 0x2B, 0xC8, 0xEC, 0xCA, 0x1C, 0x96, 0x02, 0x80, 0x21, 0x20,
    0xA4, 0x2A, 0xA3, 0x95, 0x3C, 0x26, 0xA2, 0x80, 0x0B, 0xE0, 0x6E, 0xE0,
};
/* Individual call from 65535 to 12345 on RAN 63: the header */
const uint8_t refUnitHeader[48] = {
    0xCD, 0xF5, 0x9D, 0xD7, 0xD6, 0x98, 0x0A, 0x8C, 0xB3, 0xA1, 0x24, 0xE0,
    0xD2, 0x2E, 0x21, 0x2B, 0x99, 0xE1, 0xAE, 0xD2, 0xFB, 0x4D, 0xB8, 0x36,
    0xBF, 0x2C, 0xB9, 0x8B, 0x8B, 0x1B, 0x50, 0x26, 0x03, 0xA1, 0x33, 0xE9,
    0x86, 0x5A, 0xD3, 0x65, 0xB8, 0x3C, 0xBD, 0xAE, 0x99, 0xA3, 0x09, 0x31,
};

/** Bits differing between a frame (one bit per byte) and packed bytes */
unsigned differs(const uint8_t *bits, const uint8_t *ref, unsigned n)
{
    unsigned d = 0;
    for (unsigned i = 0; i < n; i++)
        if ((bits[i] & 1) != ((ref[i / 8] >> (7 - i % 8)) & 1))
            d++;
    return d;
}

/*
 * The receive filter of NXDN TS 1-A 3.5 at sps samples a symbol, span
 * symbols either side: H(f) D(f), H the root raised cosine (roll-off 0.2),
 * D(f) = pi f T / sin(pi f T), by its inverse Fourier transform; a sum of
 * one
 */
std::vector<double> specRx(int sps, int span)
{
    const int steps = 6000;
    std::vector<double> h(2 * span * sps + 1);
    double sum = 0;
    for (size_t i = 0; i < h.size(); i++) {
        double t = ((double)i - span * sps) / sps, s = 0;
        for (int k = 0; k < steps; k++) {
            double f = (k + 0.5) * 0.6 / steps;
            double H = (f <= 0.4)
                         ? 1.0
                         : std::sqrt(0.5 * (1 + std::cos(M_PI / 0.2
                                                         * (f - 0.4))));
            double D = M_PI * f / std::sin(M_PI * f);
            s += H * D * std::cos(2 * M_PI * f * t);
        }
        h[i] = s;
        sum += s;
    }
    for (auto &v : h)
        v /= sum;
    return h;
}

/** Modulate bits (whole 40 ms periods) */
std::vector<int16_t> modulate(const std::vector<uint8_t> &bits, float outer)
{
    struct nxdnMod m;
    nxdnMod_init(&m, outer);
    std::vector<int16_t> out;
    int16_t period[NXDN_MOD_SAMPLES];
    for (size_t i = 0; i + 192 <= bits.size(); i += 192) {
        nxdnMod_period(&m, &bits[i], period);
        out.insert(out.end(), period, period + NXDN_MOD_SAMPLES);
    }
    return out;
}

/** Symbol j of a modulated stream through a filter: its centre value */
double symbolAt(const std::vector<int16_t> &s, const std::vector<double> &h,
                size_t j)
{
    /* The modulator puts symbol j's peak at sample 20 (j + 4) */
    size_t c = NXDN_MOD_SPS * (j + 4);
    size_t half = h.size() / 2;
    double y = 0;
    for (size_t i = 0; i < h.size(); i++) {
        size_t n = c + half - i;
        if (n < s.size())
            y += h[i] * s[n];
    }
    return y;
}

int level(uint8_t hi, uint8_t lo)
{
    int v = lo ? 3 : 1;
    return hi ? -v : v;
}

} // namespace

TEST_CASE("NXDN TX frames are MMDVMHost's, bit for bit", "[nxdn][tx]")
{
    struct nxdnTxCall c = { true, 4321, 77, 5 };
    uint8_t bits[384], vch[NXDN_TX_VOICE_FRAMES * NXDN_VCH_BITS];

    nxdnTx_headerFrame(bits, &c);
    REQUIRE(differs(bits, refHeader, 384) == 0);

    nxdnTx_silence(vch);
    for (unsigned p = 0; p < 4; p++) {
        nxdnTx_voiceFrame(bits, &c, p, vch);
        REQUIRE(differs(bits, refVoice[p], 96) == 0);
        REQUIRE(differs(&bits[96], refVoiceVch, 288) == 0);
    }

    nxdnTx_endFrame(bits, &c);
    REQUIRE(differs(bits, refEnd, 384) == 0);

    struct nxdnTxCall u = { false, 65535, 12345, 63 };
    nxdnTx_headerFrame(bits, &u);
    REQUIRE(differs(bits, refUnitHeader, 384) == 0);
}

TEST_CASE("NXDN TX preamble and idle symbols", "[nxdn][tx]")
{
    uint8_t pre[NXDN_TX_PAD_BITS], idle[NXDN_TX_PAD_BITS];
    nxdnTx_preamble(pre);
    nxdnTx_idle(idle);
    const uint8_t pattern = 0x5F, last[3] = { 0x57, 0x75, 0xFD };
    for (unsigned i = 0; i < NXDN_TX_PAD_BITS; i += 8)
        REQUIRE(differs(&idle[i], &pattern, 8) == 0);
    for (unsigned i = 0; i < NXDN_TX_PAD_BITS - 24; i += 8)
        REQUIRE(differs(&pre[i], &pattern, 8) == 0);
    REQUIRE(differs(&pre[NXDN_TX_PAD_BITS - 24], last, 24) == 0);
}

TEST_CASE("NXDN TX levels: +-1050 and +-350 Hz, the FSW's symbols",
          "[nxdn][tx]")
{
    /* Outer level 3000 stands for 1050 Hz: a +1 symbol is a third */
    const float outer = 3000.0f;
    auto rx = specRx(NXDN_MOD_SPS, 6);

    /* Long runs of each symbol: 01 +3, 00 +1, 10 -1, 11 -3 */
    const uint8_t dibits[4][2] = { { 0, 1 }, { 0, 0 }, { 1, 0 }, { 1, 1 } };
    for (auto &d : dibits) {
        std::vector<uint8_t> bits(3 * 192);
        for (size_t i = 0; i < bits.size(); i += 2) {
            bits[i] = d[0];
            bits[i + 1] = d[1];
        }
        auto s = modulate(bits, outer);
        double want = outer * level(d[0], d[1]) / 3.0;
        double mean = 0;
        for (int i = 0; i < NXDN_MOD_SPS; i++)
            mean += s[s.size() / 2 + i];
        mean /= NXDN_MOD_SPS;
        REQUIRE(std::fabs(mean - want) < 0.01 * outer);
        REQUIRE(std::fabs(symbolAt(s, rx, 150) - want) < 0.01 * outer);
    }

    /* The header's first ten symbols: -3 +1 -3 +3 -3 -3 +3 +3 -1 +3 */
    static const int fsw[10] = { -3, 1, -3, 3, -3, -3, 3, 3, -1, 3 };
    struct nxdnTxCall c = { true, 1, 1, 1 };
    std::vector<uint8_t> bits(2 * 192 + 384 + 192);
    nxdnTx_preamble(&bits[192]);
    nxdnTx_headerFrame(&bits[384], &c);
    auto s = modulate(bits, outer);
    for (int j = 0; j < 10; j++) {
        double y = symbolAt(s, rx, 192 + j) * 3.0 / outer;
        REQUIRE(std::fabs(y - fsw[j]) < 0.15);
    }
}

TEST_CASE("NXDN TX through the receive filter of the spec: no ISI",
          "[nxdn][tx]")
{
    /*
     * Random symbols, read at their centres after H(f) D(f). A root raised
     * cosine alone (the transmitter before 2026-12-19) left up to 0.48 of
     * the outer level here (rms 0.18; a level step is 0.67): the inverse
     * sinc lifts its band edge. Now 0.034 (rms 0.011), from cutting the
     * transmit pulse at 4 symbols. The receive filter here is cut at 6:
     * at 4 it adds its own (0.10)
     */
    const float outer = 3000.0f;
    auto rx = specRx(NXDN_MOD_SPS, 6);
    std::mt19937 rng(5);
    std::vector<uint8_t> bits(20 * 192);
    for (auto &b : bits)
        b = (uint8_t)(rng() & 1);
    auto s = modulate(bits, outer);

    double worst = 0, sq = 0;
    size_t n = 0;
    for (size_t j = 16; j + 16 < bits.size() / 2; j++) {
        double want = outer * level(bits[2 * j], bits[2 * j + 1]) / 3.0;
        double e = std::fabs(symbolAt(s, rx, j) - want) / outer;
        worst = std::max(worst, e);
        sq += e * e;
        n++;
    }
    INFO("worst " << worst << " rms " << std::sqrt(sq / n)
                  << " of the outer level");
    REQUIRE(worst < 0.06);
    REQUIRE(std::sqrt(sq / n) < 0.02);
}
