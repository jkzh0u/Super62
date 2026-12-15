/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cstring>
#include <random>
#include <string>
#include <vector>
#include "protocols/DSTAR/DstarRx.h"
#include "protocols/DV/DvTx.h"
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
