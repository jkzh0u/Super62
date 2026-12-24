/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * NXDN transmitter against independent references, not our receiver:
 *
 * - NXDN48 frames: bit for bit as MMDVMHost (g4klx, NXDNLICH/SACCH/FACCH1/Layer3/
 *   CRC/Convolution and NXDNControl's scrambler) builds them for the same
 *   call. The vectors were made on the host with MMDVMHost's classes
 *   (header and TX_REL with a SACCH IDLE message, as its NXDNControl
 *   sends them); its NXDNAudio also decodes the AMBE+2 silence frame and
 *   re-encodes it to the same 72 bits.
 * - NXDN96 frames: bit for bit the standard's own test frames (NXDN TS 2-B
 *   version 1.2, table 6.7-12).
 * - modulation: through the receive filter of NXDN TS 1-A 3.5 (root raised
 *   cosine times the inverse sinc, as MMDVM and dsd-neo receive), computed
 *   here from the formula; levels and the FSW's symbols as MMDVM's
 *   NXDN_FSW_SYMBOLS_VALUES.
 */

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstring>
#include <random>
#include <string>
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
std::vector<int16_t> modulate(const std::vector<uint8_t> &bits, float outer,
                              bool rate96 = false)
{
    struct nxdnMod m;
    nxdnMod_init(&m, outer, rate96);
    std::vector<int16_t> out;
    int16_t period[NXDN_MOD_SAMPLES];
    const size_t n = rate96 ? 384 : 192;
    for (size_t i = 0; i + n <= bits.size(); i += n) {
        nxdnMod_period(&m, &bits[i], period);
        out.insert(out.end(), period, period + NXDN_MOD_SAMPLES);
    }
    return out;
}

/** Symbol j of a modulated stream through a filter: its centre value */
double symbolAt(const std::vector<int16_t> &s, const std::vector<double> &h,
                size_t j, size_t sps = NXDN_MOD_SPS)
{
    /* The modulator puts symbol j's peak at sample sps (j + 4) */
    size_t c = sps * (j + 4);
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

/*
 * NXDN96
 */
namespace
{

std::vector<uint8_t> hexBits(const std::string &hex)
{
    std::vector<uint8_t> b;
    for (char ch : hex) {
        int v = std::stoi(std::string(1, ch), nullptr, 16);
        for (int i = 3; i >= 0; i--)
            b.push_back((uint8_t)((v >> i) & 1));
    }
    return b;
}

/** Outer symbols at this sample value on the C62 (OpMode_NXDN.cpp): +-2400 Hz
 * at 9.048 counts per Hz */
const float OUTER_C62 = 21715.2f;

/** Random bits, whole 40 ms periods of NXDN96 */
std::vector<uint8_t> randomBits(int periods, unsigned seed)
{
    std::mt19937 rng(seed);
    std::vector<uint8_t> bits(periods * 384);
    for (auto &b : bits)
        b = (uint8_t)(rng() & 1);
    return bits;
}

} // namespace

TEST_CASE("NXDN96 TX frames are the standard's test frames, bit for bit",
          "[nxdn][tx][96]")
{
    /*
     * NXDN TS 2-B version 1.2, table 6.7-12: a call at 9600 bit/s with the
     * half rate vocoder, patterns 7 to 9: header, the four frames of a
     * superframe, TX_REL
     */
    static const char *const fsw = "CDF59";
    struct Pattern {
        uint16_t id;
        uint8_t ran;
        const char *frame[6];
    } patterns[] = {
#define V_EHR                              \
    "4CAADE8B26E4F28288C68A7429A4ECD00822" \
    "CEA2FC018CECDA0AA0EE8A7E2B26CCF88A08"
#define F_7                                \
    "CAA6212C1A29AAB2CA0D202E90183A86698A" \
    "48AE03A6B021823AE2252024929A1AAEEBA0"
#define R_7                                \
    "8A1661281A28ACB08A8D20EEE02032846C8A" \
    "081E43A2B0208438A2A520E4E2A212ACEEA0"
#define F_8                                \
    "DE2E200F0B68EE408331B6EAD509A306CD8A" \
    "5C260285A160C6C8AB19B6E0D78B832E4FA0"
#define R_8                                \
    "9E9E600B0B69E842C3B1B62AA531AB04C88A" \
    "1C964281A161C0CAEB99B620A7B38B2C4AA0"
#define F_9                                \
    "DE2A222F08206AC2A314B4E295292346899A" \
    "5C2200A5A228424A8B3CB4E897AB036E0BB0"
#define R_9                                \
    "9E9A622B08216CC0E394B422E5112B448C9A" \
    "1C9240A1A2294448CBBCB428E7930B6C0EB0"
        { 1, 1,
          { "DD7D" "63C2B42E2A8A2A1" F_7, "D5DF" "CFA0A6E8A2356E8" V_EHR,
            "D57F" "CFD9F2EB1B08683" F_7, "D5DF" "63A1B4A81A8E280" V_EHR,
            "D57F" "4288302B02D07E2" F_7, "DD7D" "63C2B42E2A8A2A1" R_7 } },
        { 0x7FF8, 32,
          { "DD7D" "21C0A808230E491" F_8, "D5DF" "8DA2BACEABB10D8" V_EHR,
            "D57F" "8C519F5D77A4877" F_8, "D5DF" "21318F9F9162937" V_EHR,
            "D57F" "0888A88C0B048F9" F_8, "DD7D" "21C0A808230E491" R_8 } },
        { 0xFFEF, 63,
          { "DD7D" "6980A8CB3A124E0" F_9, "D5DF" "C5E2BA0DB2AD0A9" V_EHR,
            "D57F" "EC598D8EA9A0046" F_9, "D5DF" "697B6974C16490E" V_EHR,
            "D57F" "48D8384F3A02DE0" F_9, "DD7D" "6980A8CB3A124E0" R_9 } },
    };
    /* The tone the voice frames carry (TS 1-A 7.2.1.1) */
    auto tone = hexBits("CEA8FE83ACC458200A");
    std::vector<uint8_t> vch;
    for (unsigned i = 0; i < NXDN_TX_VOICE_FRAMES; i++)
        vch.insert(vch.end(), tone.begin(), tone.end());

    unsigned pattern = 7;
    for (const auto &p : patterns) {
        struct nxdnTxCall c = { true, p.id, p.id, p.ran, true };
        std::vector<uint8_t> f[6];
        for (auto &b : f)
            b.resize(384);
        nxdnTx_headerFrame(f[0].data(), &c);
        for (unsigned part = 0; part < 4; part++) {
            REQUIRE(nxdnTx_hasVoice(&c, part) == (part % 2 == 0));
            if (nxdnTx_hasVoice(&c, part))
                nxdnTx_voiceFrame(f[1 + part].data(), &c, part, vch.data());
            else
                nxdnTx_facchFrame(f[1 + part].data(), &c, part);
        }
        nxdnTx_endFrame(f[5].data(), &c);
        for (int i = 0; i < 6; i++) {
            INFO("pattern " << pattern << " frame " << i);
            auto want = hexBits(std::string(fsw) + p.frame[i]);
            REQUIRE(want.size() == 384);
            REQUIRE(f[i] == want);
        }
        pattern++;
    }

    /* NXDN48 has voice in every part */
    struct nxdnTxCall c48 = { true, 1, 1, 1, false };
    for (unsigned part = 0; part < 4; part++)
        REQUIRE(nxdnTx_hasVoice(&c48, part));
}

TEST_CASE("NXDN TX reference deviation of the standard at both rates",
          "[nxdn][tx][96]")
{
    /*
     * TS 1-A 3.6: +3 +3 -3 -3 repeated gives a sine of 4/pi times the outer
     * deviation: 1337 Hz at 4800 bit/s, 3056 Hz at 9600; TS 2-A 5.2.10 and
     * 5.2.11 give the limits of a transmitter, for +1 +1 -1 -1 too. One
     * count is 1 / PER_HZ Hz here
     */
    const float PER_HZ = OUTER_C62 / NXDN_MOD_OUTER_96;
    struct Case {
        bool rate96;
        uint8_t low; /* The dibits' second bit: 1 for +-3, 0 for +-1 */
        double want, min, max;
    } cases[] = {
        { false, 1, 1337, 1203, 1471 },
        { false, 0, 446, 401, 490 },
        { true, 1, 3056, 2750, 3362 },
        { true, 0, 1019, 917, 1121 },
    };
    for (const auto &k : cases) {
        std::vector<uint8_t> bits(4 * 384);
        for (size_t i = 0; i < bits.size(); i += 2) {
            bits[i] = (i / 2 % 4) >= 2;
            bits[i + 1] = k.low;
        }
        auto s = modulate(bits,
                          PER_HZ * (k.rate96 ? NXDN_MOD_OUTER_96 :
                                               NXDN_MOD_OUTER_48),
                          k.rate96);
        double hi = 0, lo = 0;
        for (size_t i = NXDN_MOD_SAMPLES; i < s.size(); i++) {
            hi = std::max(hi, s[i] / (double)PER_HZ);
            lo = std::min(lo, s[i] / (double)PER_HZ);
        }
        INFO("rate96 " << k.rate96 << " peaks " << hi << " " << lo);
        REQUIRE(hi > k.min);
        REQUIRE(hi < k.max);
        REQUIRE(-lo > k.min);
        REQUIRE(-lo < k.max);
        /* The sampled sine may miss its peak by 5 % at most (cos 18 deg) */
        REQUIRE(std::fabs(hi - k.want) < 0.05 * k.want);
        REQUIRE(std::fabs(lo + k.want) < 0.05 * k.want);
    }
}

TEST_CASE("NXDN96 TX levels, FSW, and no ISI through the standard's receive "
          "filter",
          "[nxdn][tx][96]")
{
    const int sps = NXDN_MOD_SPS / 2;
    auto rx = specRx(sps, 6);

    static const int fsw[10] = { -3, 1, -3, 3, -3, -3, 3, 3, -1, 3 };
    struct nxdnTxCall c = { true, 1, 1, 1, true };
    std::vector<uint8_t> bits(3 * 384);
    nxdnTx_idle(&bits[0]);
    nxdnTx_preamble(&bits[192]);
    nxdnTx_headerFrame(&bits[384], &c);
    auto s = modulate(bits, 3000.0f, true);
    for (int j = 0; j < 10; j++)
        REQUIRE(std::fabs(symbolAt(s, rx, 192 + j, sps) / 1000.0 - fsw[j])
                < 0.15);

    /* At the C62's level the highest peaks (1.59 times the outer level) pass
     * 16 bits (1.51 times): held at full scale, with no harm to speak of */
    for (float outer : { 3000.0f, OUTER_C62, -OUTER_C62 }) {
        bits = randomBits(60, 5);
        s = modulate(bits, outer, true);
        double worst = 0, sq = 0;
        size_t n = 0, full = 0;
        for (size_t j = 16; j + 16 < bits.size() / 2; j++) {
            double want = outer * level(bits[2 * j], bits[2 * j + 1]) / 3.0;
            double e = std::fabs((symbolAt(s, rx, j, sps) - want) / outer);
            worst = std::max(worst, e);
            sq += e * e;
            n++;
        }
        for (int16_t v : s)
            full += (v == 32767 || v == -32768);
        INFO("outer " << outer << " worst " << worst << " rms "
                      << std::sqrt(sq / n) << " at full scale " << full
                      << " of " << s.size());
        REQUIRE(worst < 0.06);
        REQUIRE(std::sqrt(sq / n) < 0.02);
        REQUIRE(full < s.size() / 1000);
    }
}

TEST_CASE("NXDN96 TX stays in its baseband", "[nxdn][tx][96]")
{
    /* TS 1-A 3.4: nothing above (1 + 0.2) / 2T, 2880 Hz. Welch's spectrum of
     * random symbols, Hann windows of 480 samples (100 Hz) */
    auto s = modulate(randomBits(100, 7), OUTER_C62, true);
    const size_t N = 480;
    std::vector<double> power(N / 2);
    for (size_t at = 0; at + N <= s.size(); at += N)
        for (size_t k = 0; k < N / 2; k++) {
            double re = 0, im = 0;
            for (size_t i = 0; i < N; i++) {
                double w = 0.5 - 0.5 * std::cos(2 * M_PI * i / N);
                double a = 2 * M_PI * k * i / N;
                re += w * s[at + i] * std::cos(a);
                im += w * s[at + i] * std::sin(a);
            }
            power[k] += re * re + im * im;
        }
    double in = 0, near = 0, far = 0;
    for (size_t k = 0; k < N / 2; k++) {
        double hz = k * 48000.0 / N;
        (hz <= 3000 ? in : hz < 6000 ? near : far) += power[k];
    }
    INFO("3 to 6 kHz " << 10 * std::log10(near / in) << " dB, above "
                       << 10 * std::log10(far / in) << " dB");
    REQUIRE(10 * std::log10(near / in) < -35);
    REQUIRE(10 * std::log10(far / in) < -42);
}
