/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>
#include "core/chlist.h"
#include "protocols/DSTAR/DstarRx.h"
#include "protocols/DV/DvTx.h"
#include "protocols/M17/DSP.hpp"
#include "protocols/YSF/YsfDemod.h"
#include "protocols/YSF/YsfLink.h"

/*
 * The transmitters (DvTx.h) through their modulators into the receivers:
 * what was sent is what is heard.
 */

namespace
{

struct DstarHeard {
    std::vector<dstarHeader> headers;
    std::vector<bool> late;
    std::vector<std::string> texts;
    std::vector<std::vector<uint8_t>> voice;
    unsigned ends = 0;
};

void onDstar(void *user, const struct dstarEvent *ev)
{
    auto *h = (DstarHeard *)user;
    switch (ev->type) {
        case DSTAR_EV_HEADER:
            h->headers.push_back(ev->u.header.h);
            h->late.push_back(ev->u.header.late);
            break;
        case DSTAR_EV_TEXT:
            h->texts.push_back(ev->u.text);
            break;
        case DSTAR_EV_VOICE:
            h->voice.push_back(std::vector<uint8_t>(
                ev->u.voice, ev->u.voice + DSTAR_VOICE_BITS));
            break;
        case DSTAR_EV_END:
            h->ends++;
            break;
        default:
            break;
    }
}

/* A D-STAR call of n voice frames as 48 kHz samples, and its voice bits */
std::vector<int16_t> dstarCall(unsigned n, std::vector<std::vector<uint8_t>> &sent,
                               float dev, unsigned skipBits)
{
    static struct dstarTxCall c;
    dstarTx_init(&c, "va3abc", "", "CQCQCQ", "", "", "Super62");
    std::vector<uint8_t> bits(DSTAR_TX_HEADER_BITS);
    dstarTx_header(&c, bits.data());
    std::mt19937 rng(11);
    for (unsigned f = 0; f < n; f++) {
        uint8_t v[9];
        for (auto &b : v)
            b = (uint8_t)rng();
        uint8_t fb[DSTAR_TX_FRAME_BITS];
        dstarTx_frame(&c, v, fb);
        sent.push_back(std::vector<uint8_t>(fb, fb + DSTAR_VOICE_BITS));
        bits.insert(bits.end(), fb, fb + DSTAR_TX_FRAME_BITS);
    }
    uint8_t e[DSTAR_TX_END_BITS];
    dstarTx_end(e);
    bits.insert(bits.end(), e, e + DSTAR_TX_END_BITS);
    bits.erase(bits.begin(), bits.begin() + skipBits);
    while (bits.size() % 192)
        bits.push_back(bits.size() & 1);

    static struct gmskMod m;
    gmskMod_init(&m, dev);
    std::vector<int16_t> out(4800, 0);
    std::vector<int16_t> period(192 * GMSK_MOD_SPS);
    for (size_t i = 0; i < bits.size(); i += 192) {
        gmskMod_bits(&m, &bits[i], 192, period.data());
        out.insert(out.end(), period.begin(), period.end());
    }
    out.insert(out.end(), 4800, 0);
    return out;
}

struct YsfHeard {
    ysfDemod demod;
    int headers = 0, ends = 0, bad = 0;
    std::string dest, src, hdrDest, hdrSrc;
    unsigned dgid = 99;
    std::vector<std::vector<uint8_t>> voice;
    unsigned voiceBad = 0;

    static void onFrame(void *user, const ysfFrame *fr)
    {
        auto *r = (YsfHeard *)user;
        ysfFich f;
        if (!ysf_decodeFich(fr->bits, &f)) {
            r->bad++;
            return;
        }
        r->dgid = f.dgid;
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
        uint8_t d[10];
        if (f.dt == YSF_DT_VD2 && ysf_decodeVd2Data(fr->bits, d)) {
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

    YsfHeard()
    {
        ysfDemod_init(&demod, onFrame, this);
    }
};

} // namespace

TEST_CASE("D-STAR transmit: header, voice, message, end", "[dstar][dvtx]")
{
    for (int pol = 0; pol < 2; pol++) {
        std::vector<std::vector<uint8_t>> sent;
        auto s = dstarCall(63, sent, pol ? -6000.0f : 6000.0f, 0);
        static struct dstarRx rx;
        DstarHeard h;
        dstarRx_init(&rx, onDstar, &h);
        dstarRx_process(&rx, s.data(), (unsigned)s.size());
        REQUIRE(h.headers.size() >= 1);
        REQUIRE_FALSE(h.late[0]);
        REQUIRE(std::string(h.headers[0].my) == "VA3ABC");
        REQUIRE(std::string(h.headers[0].ur) == "CQCQCQ");
        REQUIRE(std::string(h.headers[0].rpt1) == "DIRECT");
        REQUIRE(h.voice.size() == sent.size());
        for (size_t i = 0; i < sent.size(); i++)
            REQUIRE(h.voice[i] == sent[i]);
        REQUIRE(h.texts.size() == 1);
        REQUIRE(h.texts[0] == "Super62");
        REQUIRE(h.ends == 1);
    }
}

TEST_CASE("D-STAR transmit: a late receiver reads the header from the slow "
          "data",
          "[dstar][dvtx]")
{
    std::vector<std::vector<uint8_t>> sent;
    /* Joined after the header and the first superframe */
    auto s = dstarCall(84, sent, 6000.0f,
                       DSTAR_TX_HEADER_BITS + 21 * DSTAR_TX_FRAME_BITS + 40);
    static struct dstarRx rx;
    DstarHeard h;
    dstarRx_init(&rx, onDstar, &h);
    dstarRx_process(&rx, s.data(), (unsigned)s.size());
    REQUIRE(h.headers.size() >= 1);
    REQUIRE(h.late[0]);
    REQUIRE(std::string(h.headers[0].my) == "VA3ABC");
    REQUIRE(h.ends == 1);
}

TEST_CASE("D-STAR transmit: silence frames", "[dstar][dvtx]")
{
    static struct dstarTxCall c;
    dstarTx_init(&c, "VA3ABC", "", "CQCQCQ", "", "", "");
    uint8_t fb[DSTAR_TX_FRAME_BITS];
    dstarTx_frame(&c, NULL, fb);
    /* 0x9e, lowest bit first */
    const uint8_t first[8] = { 0, 1, 1, 1, 1, 0, 0, 1 };
    REQUIRE(memcmp(fb, first, 8) == 0);
}

TEST_CASE("YSF transmit: header, V/D mode 2 voice, end", "[ysf][dvtx]")
{
    static struct ysfTxCall c;
    ysfTx_init(&c, "ALL", "va3abc", 0);
    std::vector<uint8_t> bits(YSF_TX_FRAME_BITS);
    ysfTx_header(&c, bits.data());

    std::mt19937 rng(5);
    std::vector<std::vector<uint8_t>> sent;
    for (int f = 0; f < 24; f++) {
        uint8_t ambe[5 * 49];
        for (int k = 0; k < 5; k++) {
            std::vector<uint8_t> v(49);
            for (auto &x : v)
                x = (uint8_t)(rng() & 1);
            memcpy(&ambe[49 * k], v.data(), 49);
            sent.push_back(v);
        }
        std::vector<uint8_t> fr(YSF_TX_FRAME_BITS);
        ysfTx_voiceFrame(&c, ambe, fr.data());
        bits.insert(bits.end(), fr.begin(), fr.end());
    }
    std::vector<uint8_t> e(YSF_TX_FRAME_BITS);
    ysfTx_end(&c, e.data());
    bits.insert(bits.end(), e.begin(), e.end());
    /* A frame of nothing after, so that the end frame is let out */
    bits.insert(bits.end(), YSF_TX_FRAME_BITS, 0);

    static struct ysfMod m;
    ysfMod_init(&m, 6000.0f);
    std::vector<int16_t> s(4800, 0);
    std::vector<int16_t> period(YSF_MOD_SAMPLES);
    for (size_t i = 0; i < bits.size(); i += 2 * YSF_MOD_SYMBOLS) {
        ysfMod_period(&m, &bits[i], period.data());
        s.insert(s.end(), period.begin(), period.end());
    }
    s.insert(s.end(), 9600, 0);

    auto *hp = new YsfHeard();
    YsfHeard &h = *hp;
    for (size_t i = 0; i < s.size(); i += 480)
        ysfDemod_process(&h.demod, &s[i],
                         (unsigned)std::min<size_t>(480, s.size() - i));
    REQUIRE(h.headers == 1);
    REQUIRE(h.ends == 1);
    REQUIRE(h.hdrDest == "ALL");
    REQUIRE(h.hdrSrc == "VA3ABC");
    REQUIRE(h.dest == "ALL");
    REQUIRE(h.src == "VA3ABC");
    REQUIRE(h.dgid == 0);
    REQUIRE(h.voice.size() == sent.size());
    REQUIRE(h.voiceBad == 0);
    for (size_t i = 0; i < sent.size(); i++)
        REQUIRE(h.voice[i] == sent[i]);
    delete hp;
}

TEST_CASE("YSF transmit: silence is an AMBE+2 tone frame at the lowest level",
          "[ysf][dvtx]")
{
    uint8_t a[49];
    ysfTx_silence(a);
    for (int i = 0; i < 6; i++)
        REQUIRE(a[i] == 1);
    for (int i = 6; i < 12; i++)
        REQUIRE(a[i] == 0);
}

TEST_CASE("YSF transmit: the samples do not clip", "[ysf][dvtx]")
{
    /* As txBegin() in OpMode_DV.cpp makes its level */
    float dc = 0;
    for (size_t i = 0; i < M17::rrc_taps_48k.size(); i += 10)
        dc += M17::rrc_taps_48k[i];
    const float outer = 3.0f * 23000.0f * dc / 2400.0f * YSF_MOD_OUTER_HZ;

    static struct ysfMod m;
    for (float sign : { 1.0f, -1.0f }) {
        ysfMod_init(&m, sign * outer);

        /* The largest sample any symbols can give: all outer, in phase */
        float worst = 0;
        for (int p = 0; p < YSF_MOD_SPS; p++) {
            float sum = 0;
            for (int i = p; i < YSF_MOD_TAPS; i += YSF_MOD_SPS)
                sum += std::fabs(m.h[i]);
            worst = std::max(worst, 3 * sum * std::fabs(m.gain));
        }
        CHECK(worst < 32767.0f);

        std::mt19937 rng(1);
        std::vector<uint8_t> bits(2 * YSF_MOD_SYMBOLS);
        std::vector<int16_t> out(YSF_MOD_SAMPLES);
        int peak = 0;
        for (int n = 0; n < 400; n++) {
            for (auto &b : bits)
                b = rng() & 1;
            ysfMod_period(&m, bits.data(), out.data());
            for (int v : out)
                peak = std::max(peak, std::abs(v));
        }
        CHECK(peak < 32767);
        CHECK(peak > 28000); /* Nor wasted */
    }
}

TEST_CASE("D-STAR callsigns and repeaters as the header has them")
{
    auto norm = [](const char *in, unsigned n) {
        char out[9];
        dstarTx_callsign(in, n, out);
        return std::string(out);
    };
    REQUIRE(norm("ve3yyz b", 8) == "VE3YYZ B");
    REQUIRE(norm("W1AW B", 8) == "W1AW   B");
    REQUIRE(norm("VE3ABCDC", 8) == "VE3ABCDC");
    REQUIRE(norm("CQCQCQ", 8) == "CQCQCQ  ");
    REQUIRE(norm("  VE3KSR  ", 10) == "VE3KSR  ");
    REQUIRE(norm("", 8) == "");
    REQUIRE(norm("e", 8) == "       E"); /* echo */
    REQUIRE(norm("       U", 8) == "       U");
    REQUIRE(norm("REF001CL", 8) == "REF001CL");
    REQUIRE(norm("   ", 8 - 5) == "");

    /* As scripts/chlist.py packs RPT("VE3YYZ B") */
    const char *chars = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    uint64_t v = 0;
    for (char c : std::string("VE3YYZ "))
        v = v * 37 + (uint64_t)(strchr(chars, c) - chars);
    v = v * 8 + 1;
    REQUIRE((v >> 40) == 0);
    char out[9];
    uint64_t word = chlist_dstarWord(v & 0xff, (v >> 8) & 0xff,
                                     (v >> 16) & 0xff, (uint16_t)(v >> 24));
    REQUIRE(word == v);
    REQUIRE(chlist_dstarRpt(word, out));
    REQUIRE(std::string(out) == "VE3YYZ B");
    REQUIRE_FALSE(chlist_dstarRpt(0, out));
}

TEST_CASE("A D-STAR call through a repeater has its flag and callsigns")
{
    struct dstarTxCall c;
    dstarTx_init(&c, "VA3XYZ", "", "CQCQCQ", "VE3YYZ B", "VE3YYZ G", "hi");
    REQUIRE(c.header[0] == 0x40);
    REQUIRE(memcmp(&c.header[3], "VE3YYZ G", 8) == 0);
    REQUIRE(memcmp(&c.header[11], "VE3YYZ B", 8) == 0);
    REQUIRE(memcmp(&c.header[19], "CQCQCQ  ", 8) == 0);
}
