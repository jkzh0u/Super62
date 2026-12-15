/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstring>
#include <random>
#include <string>
#include <vector>
#include "protocols/YSF/YsfDemod.h"
#include "protocols/YSF/YsfLink.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace
{

std::vector<uint8_t> frameBits(const ysfFich &f)
{
    std::vector<uint8_t> b(YSF_FRAME_BITS, 0);
    ysf_encodeSync(b.data());
    ysf_encodeFich(&f, b.data());
    return b;
}

void pad(uint8_t *d, const char *s)
{
    memset(d, ' ', 10);
    memcpy(d, s, std::min<size_t>(10, strlen(s)));
}

struct Sent {
    std::vector<uint8_t> bits;
    std::vector<std::vector<uint8_t>> voice; /* 49 bits each */
};

/* Header, superframes of 8 V/D mode 2 frames, end */
Sent call(const char *dest, const char *src, int superframes, unsigned seed)
{
    Sent s;
    std::mt19937 rng(seed);
    uint8_t d20[20];
    pad(d20, dest);
    pad(d20 + 10, src);

    ysfFich f = {};
    f.fi = YSF_FI_HEADER;
    f.cs = 2;
    f.ft = 7;
    f.dt = YSF_DT_VD2;
    f.dgid = 5;
    auto h = frameBits(f);
    ysf_encodeData20(d20, h.data());
    s.bits.insert(s.bits.end(), h.begin(), h.end());

    for (int sf = 0; sf < superframes; sf++) {
        for (int fn = 0; fn <= 7; fn++) {
            f.fi = YSF_FI_COMMS;
            f.fn = (uint8_t)fn;
            auto b = frameBits(f);
            uint8_t d10[10];
            if (fn == 0)
                pad(d10, dest);
            else if (fn == 1)
                pad(d10, src);
            else
                memset(d10, 0, 10);
            ysf_encodeVd2Data(d10, b.data());
            for (unsigned k = 0; k < 5; k++) {
                std::vector<uint8_t> v(49);
                for (auto &x : v)
                    x = (uint8_t)(rng() & 1);
                ysf_encodeVd2Voice(v.data(), k, b.data());
                s.voice.push_back(v);
            }
            s.bits.insert(s.bits.end(), b.begin(), b.end());
        }
    }

    f.fi = YSF_FI_END;
    f.fn = 0;
    auto e = frameBits(f);
    ysf_encodeData20(d20, e.data());
    s.bits.insert(s.bits.end(), e.begin(), e.end());
    return s;
}

double rrcPulse(double t)
{
    const double a = 0.2;
    if (std::fabs(t) < 1e-9)
        return 1.0 - a + 4.0 * a / M_PI;
    if (std::fabs(std::fabs(t) - 1.0 / (4.0 * a)) < 1e-9)
        return a / std::sqrt(2.0)
             * ((1.0 + 2.0 / M_PI) * std::sin(M_PI / (4.0 * a))
                + (1.0 - 2.0 / M_PI) * std::cos(M_PI / (4.0 * a)));
    return (std::sin(M_PI * t * (1.0 - a))
            + 4.0 * a * t * std::cos(M_PI * t * (1.0 + a)))
         / (M_PI * t * (1.0 - (4.0 * a * t) * (4.0 * a * t)));
}

/* Discriminator output at 48 kHz, 4800 symbols/s off by ppm */
std::vector<int16_t> modulate(const std::vector<uint8_t> &bits, int lead,
                              double ppm, double outer, double dc, double noise,
                              bool invert, unsigned seed = 3)
{
    std::vector<double> sym;
    for (size_t i = 0; i + 1 < bits.size(); i += 2) {
        double v = bits[i + 1] ? 3.0 : 1.0;
        sym.push_back(bits[i] ? -v : v);
    }
    std::mt19937 rng(seed);
    std::normal_distribution<double> gauss(0.0, 1.0);
    double rate = 4800.0 * (1.0 + ppm * 1e-6) / 48000.0;
    size_t total = (size_t)lead + (size_t)((double)sym.size() / rate) + 4800;
    std::vector<int16_t> out(total);
    for (size_t n = 0; n < total; n++) {
        double v = 0;
        if ((long)n >= lead) {
            double t = (double)(n - lead) * rate;
            long k0 = (long)std::floor(t);
            for (long k = k0 - 5; k <= k0 + 5; k++) {
                if (k < 0 || k >= (long)sym.size())
                    continue;
                v += sym[k] * rrcPulse(t - (double)k);
            }
        }
        v = v * outer / 3.0 * (invert ? -1 : 1) + dc + noise * gauss(rng);
        out[n] = (int16_t)std::max(-32768.0, std::min(32767.0, v));
    }
    return out;
}

struct Rx {
    ysfDemod demod;
    int headers = 0, ends = 0, fichBad = 0, comms = 0;
    std::string dest, src, hdrDest, hdrSrc;
    std::vector<std::vector<uint8_t>> voice;
    unsigned voiceBad = 0;

    static void onFrame(void *user, const ysfFrame *fr)
    {
        auto *r = (Rx *)user;
        ysfFich f;
        if (!ysf_decodeFich(fr->bits, &f)) {
            r->fichBad++;
            return;
        }
        char cs[YSF_CALLSIGN_LEN + 1];
        if (f.fi == YSF_FI_HEADER || f.fi == YSF_FI_END) {
            uint8_t d[20];
            if (ysf_decodeData20(fr->bits, d)) {
                ysf_callsign(d, cs);
                r->hdrDest = cs;
                ysf_callsign(d + 10, cs);
                r->hdrSrc = cs;
            }
            (f.fi == YSF_FI_HEADER ? r->headers : r->ends)++;
            return;
        }
        r->comms++;
        if (f.dt != YSF_DT_VD2)
            return;
        uint8_t d[10];
        if (ysf_decodeVd2Data(fr->bits, d)) {
            ysf_callsign(d, cs);
            if (f.fn == 0)
                r->dest = cs;
            else if (f.fn == 1)
                r->src = cs;
        }
        for (unsigned k = 0; k < 5; k++) {
            std::vector<uint8_t> v(49);
            r->voiceBad += ysf_vd2Voice(fr->bits, k, v.data());
            r->voice.push_back(v);
        }
    }

    Rx()
    {
        ysfDemod_init(&demod, onFrame, this);
    }
};

} // namespace

TEST_CASE("YSF FICH and data channels, with errors", "[ysf][coding]")
{
    ysfFich f = {};
    f.fi = YSF_FI_COMMS;
    f.cs = 2;
    f.cm = 0;
    f.fn = 3;
    f.ft = 6;
    f.dt = YSF_DT_VD2;
    f.mr = 1;
    f.dgid = 42;
    std::vector<uint8_t> b(YSF_FRAME_BITS, 0);
    ysf_encodeFich(&f, b.data());
    uint8_t d10[10], d20[20];
    pad(d10, "VE3ABC");
    pad(d20, "ALL");
    pad(d20 + 10, "VA3XYZ");
    ysf_encodeVd2Data(d10, b.data());

    /* Errors spread over the FICH and the data channel */
    for (int i : { 41, 77, 150, 233, 241, 530, 820 })
        b[i] ^= 1;

    ysfFich g;
    REQUIRE(ysf_decodeFich(b.data(), &g));
    CHECK(g.fi == f.fi);
    CHECK(g.cs == f.cs);
    CHECK(g.fn == f.fn);
    CHECK(g.ft == f.ft);
    CHECK(g.dt == f.dt);
    CHECK(g.mr == f.mr);
    CHECK(g.dgid == f.dgid);

    uint8_t o10[10];
    REQUIRE(ysf_decodeVd2Data(b.data(), o10));
    char cs[11];
    ysf_callsign(o10, cs);
    CHECK(std::string(cs) == "VE3ABC");

    std::vector<uint8_t> c(YSF_FRAME_BITS, 0);
    ysf_encodeData20(d20, c.data());
    c[250] ^= 1;
    c[700] ^= 1;
    uint8_t o20[20];
    REQUIRE(ysf_decodeData20(c.data(), o20));
    ysf_callsign(o20, cs);
    CHECK(std::string(cs) == "ALL");
    ysf_callsign(o20 + 10, cs);
    CHECK(std::string(cs) == "VA3XYZ");

    /* Voice: one error in a repeated triplet is outvoted */
    std::vector<uint8_t> v(49), w(49);
    for (int i = 0; i < 49; i++)
        v[i] = (uint8_t)((i * 7 + 3) % 5 < 2);
    ysf_encodeVd2Voice(v.data(), 2, c.data());
    c[240 + 2 * 144 + 40] ^= 1; /* voice channel bit 0: a repeated one */
    CHECK(ysf_vd2Voice(c.data(), 2, w.data()) == 1);
    CHECK(w == v);

    /* A broken CRC is refused */
    std::vector<uint8_t> z(YSF_FRAME_BITS, 0);
    CHECK_FALSE(ysf_decodeFich(z.data(), &g));
}

TEST_CASE("YSF call received from the discriminator", "[ysf][link]")
{
    struct Case {
        double ppm, noise, dc;
        bool invert;
    } cases[] = { { 0, 0, 0, false },
                  { 80, 300, 400, false },
                  { -60, 300, -300, true },
                  { -100, 0, 0, false },
                  { 30, 900, 200, false } };

    for (auto &k : cases) {
        Sent s = call("ALL", "VE3XYZ", 3, 11);
        auto audio = modulate(s.bits, 3000, k.ppm, 6000, k.dc, k.noise,
                              k.invert);
        Rx rx;
        for (size_t i = 0; i < audio.size(); i += 480)
            ysfDemod_process(&rx.demod, &audio[i],
                             (unsigned)std::min<size_t>(480, audio.size() - i));

        INFO("ppm " << k.ppm << " invert " << k.invert);
        CHECK(rx.headers == 1);
        CHECK(rx.ends == 1);
        CHECK(rx.comms == 24);
        CHECK(rx.hdrDest == "ALL");
        CHECK(rx.hdrSrc == "VE3XYZ");
        CHECK(rx.dest == "ALL");
        CHECK(rx.src == "VE3XYZ");
        REQUIRE(rx.voice.size() == s.voice.size());
        int diff = 0, firstBad = -1, bitsBad = 0;
        for (size_t i = 0; i < s.voice.size(); i++)
            if (rx.voice[i] != s.voice[i]) {
                diff++;
                if (firstBad < 0)
                    firstBad = (int)i;
                for (int j = 0; j < 49; j++)
                    bitsBad += rx.voice[i][j] != s.voice[i][j];
            }
        INFO("frames differ " << diff << " first " << firstBad << " bits "
                              << bitsBad << " bad " << rx.voiceBad);
        /* Clean: every bit; in noise, the 22 unprotected bits of a block
         * may take an error now and then (0.1 %) */
        if (k.noise < 500)
            CHECK(diff == 0);
        else
            CHECK(bitsBad <= (int)s.voice.size() * 49 / 1000);
    }
}

TEST_CASE("YSF receiver does not lock onto noise", "[ysf][link]")
{
    std::mt19937 rng(9);
    std::normal_distribution<double> g(0.0, 3000.0);
    std::vector<int16_t> n(48000 * 3);
    for (auto &x : n)
        x = (int16_t)g(rng);
    Rx rx;
    ysfDemod_process(&rx.demod, n.data(), (unsigned)n.size());
    CHECK(rx.headers + rx.comms + rx.ends == 0);
}
