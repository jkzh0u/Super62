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
#include "protocols/DMR/DmrVoice.h"
#include "protocols/DPMR/DpmrLink.h"
#include "protocols/DPMR/DpmrTx.h"
#include "protocols/NXDN/NxdnTx.h"
#include "protocols/P25/P25Coding.h"

namespace
{

using Bits = std::vector<uint8_t>;

std::string hex(const uint8_t *bits, size_t n)
{
    static const char digits[] = "0123456789ABCDEF";
    std::string s;
    for (size_t i = 0; i < n; i += 4)
        s += digits[bits[i] << 3 | bits[i + 1] << 2 | bits[i + 2] << 1
                    | bits[i + 3]];
    return s;
}

std::string idText(uint32_t id)
{
    char t[DPMR_ID_TEXT];
    dpmr_idText(id, t);
    return t;
}

/* An AMBE+2 frame of random parameters, without errors: its 49 bits in
 * their code words */
Bits ambeFrame(std::mt19937 &rng)
{
    dmrAmbeFrame fr;
    memset(fr, 0, sizeof(fr));
    unsigned u0 = rng() & 0xFFF;
    uint32_t c0 = p25_golay24Encode((uint16_t)u0);
    uint32_t c1 = p25_golay24Encode((uint16_t)(rng() & 0xFFF)) >> 1;
    for (int i = 0; i < 24; i++)
        fr[0][i] = (char)((c0 >> i) & 1);
    unsigned pr = 16 * u0;
    for (int i = 22; i >= 0; i--) {
        pr = (173 * pr + 13849) % 65536;
        fr[1][i] = (char)(((c1 >> i) & 1) ^ (pr / 32768));
    }
    for (int i = 0; i < 11; i++)
        fr[2][i] = (char)(rng() & 1);
    for (int i = 0; i < 14; i++)
        fr[3][i] = (char)(rng() & 1);
    Bits b(72);
    dmrVoice_packFrame(fr, b.data());
    return b;
}

/* A call through the modulator the radio sends with, the periods in the
 * order OpMode_DPMR.cpp sends them */
struct Tx {
    struct nxdnMod mod;
    std::vector<int16_t> out;
    std::vector<Bits> sent;
    std::mt19937 rng{ 17 };

    explicit Tx(float outer)
    {
        nxdnMod_init(&mod, outer, false);
    }

    void period(const uint8_t *bits)
    {
        int16_t s[NXDN_MOD_SAMPLES];
        nxdnMod_period(&mod, bits, s);
        out.insert(out.end(), s, s + NXDN_MOD_SAMPLES);
    }

    void frame(const uint8_t *bits)
    {
        period(bits);
        period(bits + 192);
    }

    void call(const struct dpmrTxCall &c, int superframes)
    {
        uint8_t idle[NXDN_TX_PAD_BITS], f[DPMR_FRAME_BITS];
        nxdnTx_idle(idle);
        for (int i = 0; i < DPMR_TX_LEAD; i++)
            period(idle);
        dpmrTx_headerFrame(f, &c);
        frame(f);
        for (int i = 0; i < 4 * superframes; i++) {
            Bits tch;
            for (int k = 0; k < DPMR_TCH_FRAMES; k++) {
                sent.push_back(ambeFrame(rng));
                tch.insert(tch.end(), sent.back().begin(), sent.back().end());
            }
            dpmrTx_voiceFrame(f, &c, i % 4, tch.data());
            frame(f);
        }
        dpmrTx_endFrame(idle); /* Its first half; idle symbols after it */
        period(idle);
        nxdnTx_idle(idle);
        period(idle);
    }
};

struct Rx {
    struct dpmrLink link;
    std::vector<dpmrEvent> events;
    std::vector<Bits> voice;

    Rx()
    {
        dpmrLink_init(
            &link,
            [](void *u, const dpmrEvent *ev) {
                Rx *rx = static_cast<Rx *>(u);
                rx->events.push_back(*ev);
                if (ev->type != DPMR_EV_VOICE)
                    return;
                for (unsigned i = 0; i < DPMR_TCH_FRAMES; i++) {
                    const uint8_t *b = ev->u.voice.bits + i * DPMR_TCH_BITS;
                    rx->voice.emplace_back(b, b + DPMR_TCH_BITS);
                }
            },
            this);
    }

    void run(std::vector<int16_t> s, double noise = 0, size_t from = 0)
    {
        std::mt19937 rng(5);
        std::normal_distribution<double> gauss(0.0, 1.0);
        s.erase(s.begin(), s.begin() + (long)from);
        s.insert(s.begin(), 4800, 0);
        s.insert(s.end(), 14400, 0);
        for (auto &v : s)
            v = (int16_t)std::max(
                -32768.0, std::min(32767.0, v + noise * gauss(rng)));
        for (size_t i = 0; i < s.size(); i += 1440)
            dpmrLink_process(&link, &s[i],
                             (unsigned)std::min<size_t>(1440, s.size() - i));
    }

    const dpmrEvent &only(enum dpmrCallWhat what) const
    {
        const dpmrEvent *found = nullptr;
        for (const auto &e : events)
            if (e.type == DPMR_EV_CALL && e.u.call.what == what) {
                REQUIRE(found == nullptr);
                found = &e;
            }
        REQUIRE(found != nullptr);
        return *found;
    }
};

} // namespace

/*
 * Vectors of an encoder written apart from the firmware's, in Python, from
 * TS 102 490 clauses 5 to 9 alone; 2000 random calls more were compared with
 * it, and the control channels and headers of two recordings of other makers'
 * radios, read and encoded again, are the bits received (dpmr.md). The IDs
 * are the standard's own examples (table A.2): 1234567 called by 468956*, on
 * group B's first channel code.
 */
TEST_CASE("dPMR frames sent, against another encoder", "[dpmr][tx]")
{
    struct dpmrTxCall c = { 0x1B91FD, 0x68BF08, 48, DPMR_F_PEER };
    uint8_t f[DPMR_FRAME_BITS];
    dpmrTx_headerFrame(f, &c);
    REQUIRE(hex(f, 384) == "5F5F5F5F5F5F5F5F5F57FF5F75D577A186CB46E26142D2606D"
                           "C99C4DA645F75757A186CB46E26142D2606DC99C4DA645");

    static const char *const cch[4] = { "BE97DE303A48ABCFFF",
                                        "BC97CF303A69A8DFAF",
                                        "7F87BFF62A092DCBBF",
                                        "7D8FBFB532082AD7CE" };
    std::mt19937 rng(3);
    Bits tch(4 * 72);
    for (auto &b : tch)
        b = (uint8_t)(rng() & 1);
    for (unsigned p = 0; p < 4; p++) {
        dpmrTx_voiceFrame(f, &c, p, tch.data());
        REQUIRE(hex(f, 24) == ((p & 1) ? "F75757" : "5FF77D"));
        REQUIRE(hex(&f[24], 72) == cch[p]);
        REQUIRE(Bits(&f[96], &f[384]) == tch);
    }
    /* The two copies of the end information are the same (658 11.6) */
    dpmrTx_endFrame(f);
    REQUIRE(hex(f, 96) == "7DDFF5FF83DF173FF83DF173");
}

TEST_CASE("dPMR preamble runs on into the header", "[dpmr][tx]")
{
    struct dpmrTxCall c = { 10, 1, 48, DPMR_F_PEER };
    uint8_t f[NXDN_TX_PAD_BITS + DPMR_FRAME_BITS];
    nxdnTx_idle(f);
    dpmrTx_headerFrame(&f[NXDN_TX_PAD_BITS], &c);
    for (unsigned i = 0; i < NXDN_TX_PAD_BITS + DPMR_TX_PREAMBLE_BITS; i++)
        REQUIRE(f[i] == ((0x5F >> (7 - i % 8)) & 1));
}

TEST_CASE("dPMR channel codes by frequency", "[dpmr][tx]")
{
    /* 490 tables 6.1 and 6.2: both ends of both halves, groups A and B */
    REQUIRE(dpmrTx_autoCode(446003125, 0x01FFFF) == 1);
    REQUIRE(dpmrTx_autoCode(446096875, 0x01FFFF) == 16);
    REQUIRE(dpmrTx_autoCode(446103125, 0xFFFFFF) == 1);
    REQUIRE(dpmrTx_autoCode(446196875, 0xFFFFFF) == 16);
    REQUIRE(dpmrTx_autoCode(446003125, 10) == 48);
    REQUIRE(dpmrTx_autoCode(446096875, 10) == 63);
    REQUIRE(dpmrTx_autoCode(446103125, 10) == 48);
    REQUIRE(dpmrTx_autoCode(446196875, 10) == 63);
    /* 658 6.1.5.1 */
    REQUIRE(dpmrTx_autoCode(445996875, 0x01FFFF) == 63);
    REQUIRE(dpmrTx_autoCode(446203125, 10) == 32);
    REQUIRE(dpmrTx_autoCode(446400000, 10) == 0);
    REQUIRE(dpmrTx_autoCode(446206250, 10) == 33);

    REQUIRE(dpmrTx_code(0, 446006250, 10) == 49);
    REQUIRE(dpmrTx_code(1, 446006250, 10) == 0);
    REQUIRE(dpmrTx_code(64, 446006250, 10) == 63);
}

TEST_CASE("dPMR IDs typed", "[dpmr][tx]")
{
    /* 490 table A.2, A.3, A.4 */
    REQUIRE(dpmrTx_parseId("1234567", true) == 0x1B91FD);
    REQUIRE(dpmrTx_parseId("468956*", true) == 0x68BF08);
    REQUIRE(dpmrTx_parseId("012345*", true) == 0x02C00A);
    REQUIRE(dpmrTx_parseId("0123460", true) == 0x02C00B);
    REQUIRE(dpmrTx_parseId("999****", true) == 0xDF6767);
    REQUIRE(dpmrTx_parseId("0******", true) == 0xF8339C);
    REQUIRE(dpmrTx_parseId("9******", true) == 0xF833A5);
    REQUIRE(dpmrTx_parseId("*******", true) == 0xF833A6);
    REQUIRE(dpmrTx_parseId("#01FFFF", true) == 0x01FFFF);
    REQUIRE(dpmrTx_parseId("#01ffff", false) == 0x01FFFF);
    REQUIRE(dpmrTx_parseId("43", true) == dpmrTx_parseId("0000043", true));
    REQUIRE(idText(dpmrTx_parseId("1*", true)) == "000001*");
    REQUIRE(dpmrTx_parseId("*", true) == dpmrTx_called(0));
    for (const char *bad :
         { "", "0", "0000000", "5000000", "12345678", "12*4567", "12*****",
           "******", "*****", "12a", "#12345", "#12345G", "#", "********" })
        REQUIRE(dpmrTx_parseId(bad, true) == 0);
    REQUIRE(dpmrTx_parseId("123456*", false) == 0);
    REQUIRE(dpmrTx_parseId("*******", false) == 0);

    REQUIRE(idText(dpmrTx_called(0)) == "000000*");
    REQUIRE(idText(dpmrTx_own(0)) == "0000001");
    REQUIRE(dpmrTx_fromNumber(1234567) == 0x1B91FD);
    REQUIRE(dpmrTx_fromNumber(0) == 0);
    REQUIRE(dpmrTx_fromNumber(3000000) == 0);
    REQUIRE(dpmrTx_fromNumber(10000000) == 0);
    REQUIRE(dpmrTx_toNumber(0x1B91FD) == 1234567);
    REQUIRE(dpmrTx_toNumber(0x68BF08) == 4689560);
    REQUIRE(dpmrTx_toNumber(DPMR_ID_ISF_ALL) == 0);

    /* The * key */
    uint32_t id = 0x1B91FD;
    for (const char *want : { "123456*", "12345**", "1234***", "123****",
                              "*******", "#FFFFFF", "0000001" }) {
        id = dpmrTx_nextKind(id);
        REQUIRE(idText(id) == want);
    }

    /* Up and down */
    auto step = [](const char *from, int by) {
        return idText(dpmrTx_stepId(dpmrTx_parseId(from, true), by));
    };
    REQUIRE(step("1234567", 1) == "1234568");
    REQUIRE(step("1234567", -1) == "1234566");
    REQUIRE(step("0999999", 1) == "1000001");
    REQUIRE(step("0000001", -1) == "9999999");
    REQUIRE(step("9999999", 1) == "0000001");
    REQUIRE(step("000000*", 1) == "000001*");
    REQUIRE(step("000000*", -1) == "999999*");
    REQUIRE(step("123****", 1) == "124****");
    REQUIRE(step("*******", 1) == "*******");
    REQUIRE(step("#FFFFFF", 1) == "#FFFFFF");
    /* A common ID in a dialled ID's range: no number, left alone; 173 of the
     * 255 are a number too, and are taken as that */
    REQUIRE(dpmrTx_stepId(0x01FFFF, 1) == 0x01FFFF);
    REQUIRE(dpmrTx_isIsf(0x01FFFF));
    REQUIRE(dpmrTx_isIsf(DPMR_ID_ISF_ALL));
    REQUIRE_FALSE(dpmrTx_isIsf(0x02FFFF));
    REQUIRE(dpmrTx_parseId("0134794", true) == 0x02FFFF);
}

TEST_CASE("dPMR calls sent into the receiver", "[dpmr][tx]")
{
    static const struct {
        float outer; /* Negative: a modulator that inverts */
        double noise;
        struct dpmrTxCall call;
    } runs[] = {
        { 9500, 0, { 0x1B91FD, 0x02C00B, 48, DPMR_F_PEER } },
        { -9500, 0, { 10, 1, 63, DPMR_F_PEER } },
        { 9500, 0, { 0xF833A6, 0xFFFFFE, 0, DPMR_F_UPLINK } },
        { 9500, 0, { 0x01FFFF, 0x02FFFF, 16, DPMR_F_PEER } },
        { 3400, 1500, { 0x68BF08, 0x1B91FD, 33, DPMR_F_PEER } },
    };
    for (const auto &r : runs) {
        INFO("outer " << r.outer << " noise " << r.noise);
        Tx tx(r.outer);
        tx.call(r.call, 5);
        Rx rx;
        rx.run(tx.out, r.noise);
        const struct dpmrCall &s = rx.only(DPMR_CALL_START).u.call.call;
        REQUIRE_FALSE(s.late);
        REQUIRE(s.calledKnown);
        REQUIRE(s.ownKnown);
        const dpmrEvent &end = rx.only(DPMR_CALL_END);
        REQUIRE(end.u.call.endHeard);
        const struct dpmrCall &d = end.u.call.call;
        REQUIRE(d.called == r.call.called);
        REQUIRE(d.own == r.call.own);
        REQUIRE(d.codeKnown);
        REQUIRE(d.code == r.call.code);
        REQUIRE(d.format == r.call.format);
        REQUIRE(d.mode == DPMR_M_VOICE);
        REQUIRE_FALSE(d.scrambled);
        REQUIRE_FALSE(d.otherVocoder);
        REQUIRE(rx.link.demod.inverted == (r.outer < 0));
        REQUIRE(rx.voice.size() == 80);
        if (r.noise == 0)
            REQUIRE(rx.voice == tx.sent);
    }
}

TEST_CASE("dPMR call sent, joined late", "[dpmr][tx]")
{
    struct dpmrTxCall c = { 0x1B91FD, 0x02C00B, 48, DPMR_F_PEER };
    for (unsigned cut = 0; cut < 4; cut++) {
        INFO("frame " << cut);
        Tx tx(9500);
        tx.call(c, 4);
        Rx rx;
        /* After the preamble and header */
        rx.run(tx.out, 0,
               (DPMR_TX_LEAD + 2 + 2 * cut) * NXDN_MOD_SAMPLES + 100);
        const struct dpmrCall &d = rx.only(DPMR_CALL_END).u.call.call;
        REQUIRE(d.late);
        REQUIRE(rx.only(DPMR_CALL_END).u.call.endHeard);
        REQUIRE(d.called == c.called);
        REQUIRE(d.own == c.own);
        REQUIRE(d.code == c.code);
        REQUIRE(rx.voice.size() >= 64 - 4 * (cut + 2));
        REQUIRE(std::equal(rx.voice.rbegin(), rx.voice.rend(),
                           tx.sent.rbegin()));
    }
}
