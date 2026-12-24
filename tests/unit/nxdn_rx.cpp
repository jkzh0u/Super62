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
#include <utility>
#include <initializer_list>
#include "protocols/NXDN/NxdnCoding.h"
#include "protocols/NXDN/NxdnLink.h"
#include "protocols/NXDN/NxdnStatus.h"
#include "protocols/NXDN/NxdnTrunk.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace
{

/* LICHs of a conventional call, direction inbound (a mobile) */
const uint8_t LICH_HEADER = (NXDN_RFCT_RDCH << 6) | (NXDN_FCT_SACCH_NS << 4)
                          | (NXDN_STEAL_FACCH << 2);
const uint8_t LICH_VOICE = (NXDN_RFCT_RDCH << 6) | (NXDN_FCT_SACCH_SS << 4)
                         | (NXDN_STEAL_NONE << 2);

struct Call {
    uint16_t src, dst;
    bool group;
    uint8_t ran;
    uint8_t cipher;
};

void vcallMessage(const Call &c, uint8_t msg[10])
{
    memset(msg, 0, 10);
    msg[0] = NXDN_MSG_VCALL;
    msg[1] = 0;
    msg[2] = c.group ? 0x20 : 0x80;
    msg[3] = (uint8_t)(c.src >> 8);
    msg[4] = (uint8_t)c.src;
    msg[5] = (uint8_t)(c.dst >> 8);
    msg[6] = (uint8_t)c.dst;
    msg[7] = (uint8_t)(c.cipher << 6);
}

void sacchOf(uint8_t structure, uint8_t ran, const uint8_t *msg, unsigned part,
             uint8_t out[4])
{
    memset(out, 0, 4);
    out[0] = (uint8_t)((structure << 6) | (ran & 0x3F));
    for (unsigned i = 0; i < 18; i++) {
        unsigned o = 18 * part + i;
        unsigned b = msg ? (msg[o / 8] >> (7 - o % 8)) & 1 : 0;
        unsigned p = 8 + i;
        if (b)
            out[p / 8] |= (uint8_t)(0x80 >> (p % 8));
    }
}

std::vector<uint8_t> frame(uint8_t lich, const uint8_t sacch[4],
                           const uint8_t *facch, const uint8_t *vch)
{
    std::vector<uint8_t> f(384, 0);
    nxdn_putFsw(f.data());
    nxdn_putLich(f.data(), lich);
    nxdn_putSacch(f.data(), sacch);
    if (facch != nullptr) {
        nxdn_putFacch1(f.data(), NXDN_PAYLOAD_AT, facch);
        nxdn_putFacch1(f.data(), NXDN_PAYLOAD_AT + NXDN_FACCH1_BITS, facch);
    }
    if (vch != nullptr)
        memcpy(&f[NXDN_PAYLOAD_AT], vch, 4 * NXDN_VCH_BITS);
    nxdn_scramble(f.data());
    return f;
}

/* A call: headers, superframes of voice, then the end */
std::vector<uint8_t> callBits(const Call &c, int superframes,
                              std::vector<uint8_t> *voiceSent,
                              bool header = true, unsigned seed = 1)
{
    std::mt19937 rng(seed);
    std::vector<uint8_t> bits;
    uint8_t msg[10], sacch[4];
    vcallMessage(c, msg);

    if (header) {
        sacchOf(NXDN_SR_SINGLE, c.ran, nullptr, 0, sacch);
        for (int i = 0; i < 2; i++) {
            auto f = frame(LICH_HEADER, sacch, msg, nullptr);
            bits.insert(bits.end(), f.begin(), f.end());
        }
    }
    for (int s = 0; s < superframes; s++) {
        for (unsigned part = 0; part < 4; part++) {
            static const uint8_t sr[4] = { NXDN_SR_1_4, NXDN_SR_2_4,
                                           NXDN_SR_3_4, NXDN_SR_4_4 };
            sacchOf(sr[part], c.ran, msg, part, sacch);
            uint8_t vch[4 * NXDN_VCH_BITS];
            for (auto &b : vch)
                b = (uint8_t)(rng() & 1);
            if (voiceSent)
                voiceSent->insert(voiceSent->end(), vch, vch + sizeof(vch));
            auto f = frame(LICH_VOICE, sacch, nullptr, vch);
            bits.insert(bits.end(), f.begin(), f.end());
        }
    }
    uint8_t rel[10] = { NXDN_MSG_TX_REL };
    rel[3] = (uint8_t)(c.src >> 8);
    rel[4] = (uint8_t)c.src;
    sacchOf(NXDN_SR_SINGLE, c.ran, nullptr, 0, sacch);
    auto f = frame(LICH_HEADER, sacch, rel, nullptr);
    bits.insert(bits.end(), f.begin(), f.end());
    return bits;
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

/*
 * A transmitter's pulse (NXDN TS 1-A 3.4): the root raised cosine times
 * the sinc of a held symbol, i.e. the root raised cosine averaged over one
 * symbol. Tabled every 1/480 symbol over +-5.5 symbols, interpolated
 */
double txPulse(double t)
{
    static const int res = 480, half = 11 * res / 2;
    static std::vector<double> table;
    if (table.empty()) {
        table.resize(2 * half + 1);
        for (int i = 0; i <= 2 * half; i++) {
            double u = (double)(i - half) / res, s = 0;
            for (int k = 0; k < 64; k++)
                s += rrcPulse(u - 0.5 + (k + 0.5) / 64);
            table[i] = s / 64;
        }
    }
    double x = t * res + half;
    if (x < 0 || x >= 2 * half)
        return 0;
    int i = (int)x;
    double f = x - i;
    return table[i] * (1 - f) + table[i + 1] * f;
}

/* Discriminator output at 48 kHz: lead samples first, 2400 symbols/s (or
 * baud) off by ppm, outer symbols at +-outer */
std::vector<int16_t> modulate(const std::vector<uint8_t> &bits, int lead,
                              double ppm, double outer, double dc, double noise,
                              bool invert, unsigned seed = 3,
                              double baud = 2400.0)
{
    std::vector<double> sym;
    for (size_t i = 0; i + 1 < bits.size(); i += 2) {
        double v = bits[i + 1] ? 3.0 : 1.0;
        sym.push_back(bits[i] ? -v : v);
    }

    std::mt19937 rng(seed);
    std::normal_distribution<double> gauss(0.0, 1.0);
    double rate = baud * (1.0 + ppm * 1e-6) / 48000.0;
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
                v += sym[k] * txPulse(t - (double)k);
            }
        }
        v = v * outer / 3.0 * (invert ? -1 : 1) + dc + noise * gauss(rng);
        out[n] = (int16_t)std::max(-32768.0, std::min(32767.0, v));
    }
    return out;
}

struct Rx {
    struct nxdnLink link;
    std::vector<nxdnEvent> events;
    std::vector<uint8_t> voice;
    std::vector<std::vector<uint8_t>> control; /* CAC messages, copied */

    Rx()
    {
        nxdnLink_init(
            &link,
            [](void *u, const nxdnEvent *ev) {
                Rx *rx = static_cast<Rx *>(u);
                rx->events.push_back(*ev);
                if (ev->type == NXDN_EV_CONTROL)
                    rx->control.emplace_back(ev->u.control.msg,
                                             ev->u.control.msg + 19);
                if (ev->type == NXDN_EV_VOICE)
                    rx->voice.insert(rx->voice.end(), ev->u.voice.bits,
                                     ev->u.voice.bits
                                         + ev->u.voice.frames * NXDN_VCH_BITS);
            },
            this);
    }

    void run(const std::vector<int16_t> &s)
    {
        for (size_t i = 0; i < s.size(); i += 1440)
            nxdnLink_process(&link, &s[i],
                             (unsigned)std::min<size_t>(1440, s.size() - i));
    }

    int count(enum nxdnCallWhat what) const
    {
        int n = 0;
        for (const auto &e : events)
            if (e.type == NXDN_EV_CALL && e.u.call.what == what)
                n++;
        return n;
    }

    nxdnCall last(enum nxdnCallWhat what) const
    {
        nxdnCall c = {};
        for (const auto &e : events)
            if (e.type == NXDN_EV_CALL && e.u.call.what == what)
                c = e.u.call.call;
        return c;
    }
};

/* Bit errors between what was sent and what came out, over the shorter */
size_t bitErrors(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b)
{
    size_t n = std::min(a.size(), b.size()), e = 0;
    for (size_t i = 0; i < n; i++)
        e += (a[i] != b[i]);
    return e;
}

} // namespace

TEST_CASE("NXDN SACCH and FACCH1 coding", "[nxdn][coding]")
{
    std::mt19937 rng(11);
    for (int trial = 0; trial < 50; trial++) {
        uint8_t sacch[4] = { (uint8_t)rng(), (uint8_t)rng(), (uint8_t)rng(),
                             (uint8_t)(rng() & 0xC0) };
        uint8_t msg[10];
        for (auto &b : msg)
            b = (uint8_t)rng();
        std::vector<uint8_t> f(384, 0);
        nxdn_putSacch(f.data(), sacch);
        nxdn_putFacch1(f.data(), NXDN_PAYLOAD_AT, msg);
        nxdn_putFacch1(f.data(), NXDN_PAYLOAD_AT + NXDN_FACCH1_BITS, msg);

        /* An error in each is always corrected (the punctured codes do
         * most of 3, measured below) */
        f[NXDN_SACCH_AT + rng() % NXDN_SACCH_BITS] ^= 1;
        f[NXDN_PAYLOAD_AT + rng() % NXDN_FACCH1_BITS] ^= 1;
        uint8_t s2[4], m2[10];
        REQUIRE(nxdn_sacch(f.data(), nullptr, s2));
        REQUIRE(memcmp(sacch, s2, 4) == 0);
        REQUIRE(nxdn_facch1(f.data(), nullptr, NXDN_PAYLOAD_AT, m2));
        REQUIRE(memcmp(msg, m2, 10) == 0);

        /* A corrupt field fails its CRC */
        for (int i = 0; i < NXDN_SACCH_BITS; i += 2)
            f[NXDN_SACCH_AT + i] ^= 1;
        REQUIRE_FALSE(nxdn_sacch(f.data(), nullptr, s2));
    }

    /* The LICH parity, and the scrambler undone by itself */
    for (unsigned lich = 0; lich < 256; lich += 2) {
        std::vector<uint8_t> f(384, 0);
        nxdn_putLich(f.data(), (uint8_t)lich);
        uint8_t got = nxdn_lich(f.data());
        REQUIRE((got & 0xFE) == lich);
        REQUIRE(nxdn_lichValid(got));
        REQUIRE_FALSE(nxdn_lichValid(got ^ 1));
    }
    std::vector<uint8_t> f(384), g;
    for (auto &b : f)
        b = (uint8_t)(rng() & 1);
    g = f;
    nxdn_scramble(g.data());
    REQUIRE(g != f);
    REQUIRE(memcmp(f.data(), g.data(), 20) == 0); /* Not the FSW */
    nxdn_scramble(g.data());
    REQUIRE(g == f);
}

TEST_CASE("NXDN codes correct most of three errors", "[nxdn][coding]")
{
    std::mt19937 rng(21);
    int sacchOk = 0, facchOk = 0;
    const int trials = 400;
    for (int t = 0; t < trials; t++) {
        uint8_t sacch[4] = { (uint8_t)rng(), (uint8_t)rng(), (uint8_t)rng(),
                             (uint8_t)(rng() & 0xC0) };
        uint8_t msg[10];
        for (auto &b : msg)
            b = (uint8_t)rng();
        std::vector<uint8_t> f(384, 0);
        nxdn_putSacch(f.data(), sacch);
        nxdn_putFacch1(f.data(), NXDN_PAYLOAD_AT, msg);
        std::vector<unsigned> s(NXDN_SACCH_BITS), p(NXDN_FACCH1_BITS);
        for (unsigned i = 0; i < s.size(); i++)
            s[i] = i;
        for (unsigned i = 0; i < p.size(); i++)
            p[i] = i;
        std::shuffle(s.begin(), s.end(), rng);
        std::shuffle(p.begin(), p.end(), rng);
        for (int e = 0; e < 3; e++) {
            f[NXDN_SACCH_AT + s[e]] ^= 1;
            f[NXDN_PAYLOAD_AT + p[e]] ^= 1;
        }
        uint8_t s2[4], m2[10];
        sacchOk += nxdn_sacch(f.data(), nullptr, s2)
                && memcmp(s2, sacch, 4) == 0;
        facchOk += nxdn_facch1(f.data(), nullptr, NXDN_PAYLOAD_AT, m2)
                && memcmp(m2, msg, 10) == 0;
    }
    REQUIRE(sacchOk >= trials * 93 / 100);
    REQUIRE(facchOk >= trials * 93 / 100);
}

TEST_CASE("NXDN soft decisions correct what hard ones do not", "[nxdn][coding]")
{
    /* Five errors in a SACCH, each on a weak bit: too many for hard
     * decisions, not when the decoder knows which bits are weak */
    std::mt19937 rng(4);
    int softOk = 0, hardOk = 0;
    for (int trial = 0; trial < 100; trial++) {
        uint8_t sacch[4] = { (uint8_t)rng(), (uint8_t)rng(), (uint8_t)rng(),
                             (uint8_t)(rng() & 0xC0) };
        std::vector<uint8_t> f(384, 0), soft(384, 220);
        nxdn_putSacch(f.data(), sacch);
        for (int e = 0; e < 5; e++) {
            unsigned p = NXDN_SACCH_AT + rng() % NXDN_SACCH_BITS;
            f[p] ^= 1;
            soft[p] = 20;
        }
        uint8_t out[4];
        softOk += nxdn_sacch(f.data(), soft.data(), out)
               && memcmp(out, sacch, 4) == 0;
        hardOk += nxdn_sacch(f.data(), nullptr, out)
               && memcmp(out, sacch, 4) == 0;
    }
    REQUIRE(softOk > hardOk);
    REQUIRE(softOk >= 90);
}

TEST_CASE("NXDN VCALL", "[nxdn][link]")
{
    Call c = { 1234, 4321, true, 0, NXDN_CIPHER_NONE };
    uint8_t msg[10];
    vcallMessage(c, msg);
    nxdnCall got = {};
    REQUIRE(nxdnLink_parseVcall(msg, &got));
    REQUIRE(got.ids);
    REQUIRE(got.src == 1234);
    REQUIRE(got.dst == 4321);
    REQUIRE(got.group);
    REQUIRE(got.cipher == NXDN_CIPHER_NONE);

    c.group = false;
    c.cipher = NXDN_CIPHER_AES;
    vcallMessage(c, msg);
    REQUIRE(nxdnLink_parseVcall(msg, &got));
    REQUIRE_FALSE(got.group);
    REQUIRE(got.cipher == NXDN_CIPHER_AES);

    msg[0] = NXDN_MSG_TX_REL;
    REQUIRE_FALSE(nxdnLink_parseVcall(msg, &got));
}

TEST_CASE("NXDN48 call received from the discriminator", "[nxdn][link]")
{
    Call c = { 2001, 100, true, 0, NXDN_CIPHER_NONE };

    struct Case {
        double ppm, outer, dc, noise;
        bool invert;
    } cases[] = {
        { 0, 3000, 0, 0, false },
        { 60, 3000, 400, 150, false },
        { -60, 2000, -300, 150, true },
        { 0, 3000, 0, 450, false },
    };

    for (const auto &k : cases) {
        std::vector<uint8_t> sent;
        Rx rx;
        rx.run(modulate(callBits(c, 4, &sent), 7777, k.ppm, k.outer, k.dc,
                        k.noise, k.invert));

        INFO("ppm " << k.ppm << " noise " << k.noise << " invert " << k.invert);
        REQUIRE(rx.count(NXDN_CALL_START) == 1);
        REQUIRE(rx.count(NXDN_CALL_END) == 1);
        nxdnCall s = rx.last(NXDN_CALL_START);
        REQUIRE(s.ids);
        REQUIRE_FALSE(s.lateEntry);
        REQUIRE(s.src == 2001);
        REQUIRE(s.dst == 100);
        REQUIRE(s.group);
        REQUIRE(s.ranKnown);
        REQUIRE(s.ran == 0);
        REQUIRE(rx.link.demod.inverted == k.invert);

        /* All 16 frames of speech, as sent */
        REQUIRE(rx.voice.size() == sent.size());
        REQUIRE(bitErrors(rx.voice, sent) <= sent.size() / 200);
    }
}

TEST_CASE("NXDN call joined late is named from the SACCH", "[nxdn][link]")
{
    Call c = { 77, 17, true, 17, NXDN_CIPHER_NONE };
    Rx rx;
    rx.run(
        modulate(callBits(c, 3, nullptr, false), 5000, 0, 3000, 0, 100, false));

    REQUIRE(rx.count(NXDN_CALL_START) == 1);
    REQUIRE(rx.count(NXDN_CALL_UPDATE) >= 1);
    nxdnCall u = rx.last(NXDN_CALL_UPDATE);
    REQUIRE(u.ids);
    REQUIRE(u.lateEntry);
    REQUIRE(u.src == 77);
    REQUIRE(u.dst == 17);
    REQUIRE(u.ran == 17);
    REQUIRE(rx.count(NXDN_CALL_END) == 1);
}

TEST_CASE("NXDN encrypted call is named, its voice marked", "[nxdn][link]")
{
    Call c = { 5, 6, true, 0, NXDN_CIPHER_DES };
    Rx rx;
    rx.run(modulate(callBits(c, 2, nullptr), 3000, 0, 3000, 0, 100, false));

    REQUIRE(rx.last(NXDN_CALL_START).cipher == NXDN_CIPHER_DES);
    int voice = 0;
    for (const auto &e : rx.events)
        if (e.type == NXDN_EV_VOICE) {
            voice++;
            REQUIRE(e.u.voice.encrypted);
        }
    REQUIRE(voice == 8);
}

TEST_CASE("NXDN receiver does not lock onto noise or FM", "[nxdn][link]")
{
    /* Noise, then a 1 kHz tone with deviation like speech */
    std::mt19937 rng(8);
    std::normal_distribution<double> gauss(0.0, 3000.0);
    std::vector<int16_t> s(48000 * 4);
    for (size_t i = 0; i < s.size(); i++) {
        double v = (i < s.size() / 2) ?
                       gauss(rng) :
                       4000.0 * std::sin(2 * M_PI * 1000.0 * i / 48000.0);
        s[i] = (int16_t)std::max(-32768.0, std::min(32767.0, v));
    }
    Rx rx;
    rx.run(s);
    REQUIRE(rx.count(NXDN_CALL_START) == 0);
    for (const auto &e : rx.events)
        REQUIRE(e.type != NXDN_EV_VOICE);
}

TEST_CASE("NXDN call stopped on the keypad is hidden and silent until it ends",
          "[nxdn][status]")
{
    nxdnStatus_reset(160000000);

    nxdnEvent call;
    memset(&call, 0, sizeof(call));
    call.type = NXDN_EV_CALL;
    call.u.call.what = NXDN_CALL_START;
    call.u.call.call.ids = true;
    call.u.call.call.group = true;
    call.u.call.call.dst = 100;
    call.u.call.call.src = 2001;
    REQUIRE(nxdnStatus_onEvent(&call, 1000));

    nxdnEvent voice;
    memset(&voice, 0, sizeof(voice));
    voice.type = NXDN_EV_VOICE;
    REQUIRE(nxdnStatus_onEvent(&voice, 1100));

    REQUIRE(nxdnStatus_stopCall(1200));
    nxdnStatus st;
    nxdn_getStatus(&st);
    REQUIRE(nxdn_shownCall(&st, 1300) == nullptr);
    REQUIRE(st.nRecent >= 1);

    REQUIRE_FALSE(nxdnStatus_onEvent(&voice, 1400));
    call.u.call.what = NXDN_CALL_END;
    REQUIRE_FALSE(nxdnStatus_onEvent(&call, 1500));

    call.u.call.what = NXDN_CALL_START;
    REQUIRE(nxdnStatus_onEvent(&call, 2000));
    REQUIRE(nxdnStatus_onEvent(&voice, 2100));
    nxdn_getStatus(&st);
    REQUIRE(nxdn_shownCall(&st, 2100) != nullptr);
}

namespace
{

void putField(uint8_t *msg, unsigned at, unsigned n, uint32_t v)
{
    for (unsigned i = 0; i < n; i++) {
        unsigned b = (v >> (n - 1 - i)) & 1, o = at + i;
        if (b)
            msg[o / 8] |= (uint8_t)(0x80 >> (o % 8));
        else
            msg[o / 8] &= (uint8_t) ~(0x80 >> (o % 8));
    }
}

/* A message in a CAC's 155 bits: structure and RAN, then the message */
void cacOf(uint8_t ran, const uint8_t *msg, uint8_t cac[NXDN_CAC_BYTES])
{
    memset(cac, 0, NXDN_CAC_BYTES);
    cac[0] = (uint8_t)(ran & 0x3F);
    for (unsigned i = 0; i < 147; i++)
        putField(cac, 8 + i, 1, (msg[i / 8] >> (7 - i % 8)) & 1);
}

void assignment(uint8_t type, uint16_t src, uint16_t dst, uint16_t channel,
                uint8_t msg[19], bool emergency = false, uint8_t callType = 1)
{
    memset(msg, 0, 19);
    msg[0] = type;
    putField(msg, 8, 8, emergency ? 0x80 : 0);
    putField(msg, 16, 3, callType);
    putField(msg, 24, 16, src);
    putField(msg, 40, 16, dst);
    putField(msg, 62, 10, channel);
}

void cchInfo(uint32_t location, uint16_t ch1, bool current, uint16_t ch2,
             uint8_t msg[19])
{
    memset(msg, 0, 19);
    msg[0] = NXDN_MSG_CCH_INFO;
    putField(msg, 8, 24, location);
    putField(msg, 32, 6, current ? 0x20 : 0);
    putField(msg, 38, 10, ch1);
    putField(msg, 54, 10, ch2);
}

void siteInfo(uint32_t location, uint16_t cc1, uint16_t cc2, uint8_t msg[19],
              uint32_t ca = 0)
{
    memset(msg, 0, 19);
    msg[0] = NXDN_MSG_SITE_INFO;
    putField(msg, 8, 24, location);
    putField(msg, 88, 24, ca);
    putField(msg, 124, 10, cc1);
    putField(msg, 134, 10, cc2);
}

/* Control channel frames (outbound CAC), scrambled */
const uint8_t LICH_CAC = (NXDN_RFCT_RCCH << 6) | NXDN_LICH_OUTBOUND;

std::vector<uint8_t> ccFrame(uint8_t ran, const uint8_t msg[19])
{
    std::vector<uint8_t> f(384, 0);
    uint8_t cac[NXDN_CAC_BYTES];
    cacOf(ran, msg, cac);
    nxdn_putFsw(f.data());
    nxdn_putLich(f.data(), LICH_CAC);
    nxdn_putCac(f.data(), cac);
    nxdn_scramble(f.data());
    return f;
}

} // namespace

TEST_CASE("NXDN LICH parity, conventional and trunked", "[nxdn][coding]")
{
    /* The conventional codes as MMDVMHost tabulates them */
    REQUIRE(nxdn_lichValid(0x81));
    REQUIRE(nxdn_lichValid(0xB7));
    REQUIRE(nxdn_lichValid(0x90));
    REQUIRE_FALSE(nxdn_lichValid(0x91));
    /* Trunked: a traffic channel's header (RTCH), the control channel */
    REQUIRE(nxdn_lichValid(0x41));
    REQUIRE(nxdn_lichValid(0x02));
    REQUIRE_FALSE(nxdn_lichValid(0x03));
}

TEST_CASE("NXDN CAC coding", "[nxdn][coding][trunk]")
{
    std::mt19937 rng(11);
    int ok = 0, falsePass = 0;
    for (int t = 0; t < 200; t++) {
        uint8_t in[NXDN_CAC_BYTES];
        for (auto &b : in)
            b = (uint8_t)rng();
        in[19] &= 0xE0; /* 155 bits */
        std::vector<uint8_t> f(384, 0);
        nxdn_putCac(f.data(), in);

        uint8_t out[NXDN_CAC_BYTES];
        REQUIRE(nxdn_cac(f.data(), nullptr, out));
        REQUIRE(memcmp(in, out, NXDN_CAC_BYTES) == 0);

        /* A few errors: corrected */
        std::vector<unsigned> pos(NXDN_CAC_BITS);
        for (unsigned i = 0; i < pos.size(); i++)
            pos[i] = i;
        std::shuffle(pos.begin(), pos.end(), rng);
        for (int e = 0; e < 5; e++)
            f[NXDN_CAC_AT + pos[e]] ^= 1;
        ok += nxdn_cac(f.data(), nullptr, out)
           && memcmp(in, out, NXDN_CAC_BYTES) == 0;

        /* Noise: refused */
        for (unsigned i = 0; i < NXDN_CAC_BITS; i++)
            f[NXDN_CAC_AT + i] = (uint8_t)(rng() & 1);
        falsePass += nxdn_cac(f.data(), nullptr, out);
    }
    REQUIRE(ok >= 190);
    REQUIRE(falsePass == 0);
}

TEST_CASE("NXDN control channel messages are read", "[nxdn][trunk]")
{
    uint8_t msg[19];
    nxdnCcMsg m;

    assignment(NXDN_MSG_VCALL_ASSGN, 1234, 299, 0x2A5, msg, true);
    REQUIRE(nxdnTrunk_parse(msg, false, &m));
    REQUIRE(m.type == NXDN_MSG_VCALL_ASSGN);
    REQUIRE(m.src == 1234);
    REQUIRE(m.dst == 299);
    REQUIRE(m.channel == 0x2A5);
    REQUIRE(m.group);
    REQUIRE(m.emergency);

    assignment(NXDN_MSG_VCALL_ASSGN_DUP, 7, 8, 3, msg, false, 4);
    REQUIRE(nxdnTrunk_parse(msg, false, &m));
    REQUIRE_FALSE(m.group);
    REQUIRE_FALSE(m.emergency);

    cchInfo(0x0102CA, 16, true, 32, msg);
    REQUIRE(nxdnTrunk_parse(msg, false, &m));
    REQUIRE(m.location == 0x0102CA);
    REQUIRE(m.cc1 == 16);
    REQUIRE(m.cc1Current);
    REQUIRE(m.cc2 == 32);

    /* DFA: 400 MHz base, 3.125 kHz steps */
    siteInfo(0x0102CA, 5, 6, msg, (1u << 23) | (3u << 21) | (3u << 18));
    REQUIRE(nxdnTrunk_parse(msg, false, &m));
    REQUIRE(m.dfa);
    REQUIRE(m.dfaStep == 3);
    REQUIRE(m.dfaBase == 3);
    REQUIRE(m.cc1 == 5);
    REQUIRE(m.cc2 == 6);

    msg[0] = NXDN_MSG_IDLE;
    REQUIRE_FALSE(nxdnTrunk_parse(msg, false, &m));
}

TEST_CASE("NXDN control channel received from the discriminator",
          "[nxdn][trunk]")
{
    std::vector<uint8_t> bits;
    uint8_t msg[19];
    for (int i = 0; i < 6; i++) {
        if (i % 2 == 0)
            siteInfo(0xABCDEF, 100, 116, msg);
        else
            assignment(NXDN_MSG_VCALL_ASSGN, 500 + i, 299, 101, msg);
        auto f = ccFrame(1, msg);
        bits.insert(bits.end(), f.begin(), f.end());
    }
    Rx rx;
    rx.run(modulate(bits, 3333, 40, 3000, 200, 150, false));

    REQUIRE(rx.control.size() >= 5);
    int assignments = 0;
    for (const auto &c : rx.control) {
        nxdnCcMsg m;
        REQUIRE(nxdnTrunk_parse(c.data(), false, &m));
        if (m.type == NXDN_MSG_VCALL_ASSGN) {
            assignments++;
            REQUIRE(m.dst == 299);
            REQUIRE(m.channel == 101);
        } else {
            REQUIRE(m.location == 0xABCDEF);
        }
    }
    REQUIRE(assignments >= 2);
    REQUIRE(rx.link.ranKnown);
    REQUIRE(rx.link.ran == 1);
    REQUIRE(rx.count(NXDN_CALL_START) == 0);
}

namespace
{

/* OnQ CN Tower as in the list: control channels, then traffic channels */
const uint32_t ONQ[] = { 422200000, 422300000, 422637500, 422206250, 422212500,
                         422237500, 422312500, 422337500, 422400000, 422406250,
                         422412500, 422437500, 422500000, 422506250, 422512500,
                         422537500, 422600000, 422606250, 422612500,
                         /* A GO channel: too far to be a candidate */
                         160830000 };

void onq(nxdnTrunk &t)
{
    memset(&t, 0, sizeof(t));
    nxdnTrunk_init(&t, 422300000);
    for (uint32_t hz : ONQ)
        nxdnTrunk_addKnown(&t, hz);
}

nxdnTrunkAction assign(nxdnTrunk &t, uint16_t src, uint16_t dst,
                       uint16_t channel, long long now)
{
    uint8_t msg[19];
    nxdnCcMsg m;
    assignment(NXDN_MSG_VCALL_ASSGN, src, dst, channel, msg);
    nxdnTrunk_parse(msg, false, &m);
    return nxdnTrunk_control(&t, &m, 1, now);
}

/* Measured levels: the given frequencies at their level, the rest -118 */
nxdnTrunkAction measure(nxdnTrunk &t,
                        std::initializer_list<std::pair<uint32_t, int>> lv,
                        long long now)
{
    std::vector<int16_t> dbm(t.nCand, -118);
    for (unsigned i = 0; i < t.nCand; i++)
        for (auto &p : lv)
            if (t.cand[i] == p.first)
                dbm[i] = (int16_t)p.second;
    return nxdnTrunk_measured(&t, dbm.data(), now);
}

} // namespace

TEST_CASE("NXDN follower learns a traffic channel", "[nxdn][trunk]")
{
    nxdnTrunk t;
    onq(t);
    long long now = 1000;

    /* Not known: the list channels near the control channel measured */
    REQUIRE(assign(t, 475, 141, 40, now) == NXDN_TRUNK_MEASURE);
    REQUIRE(t.nCand == 18); /* Not the control channel on, not GO's */
    for (unsigned i = 0; i < t.nCand; i++) {
        REQUIRE(t.cand[i] != 422300000);
        REQUIRE(t.cand[i] != 160830000);
    }
    REQUIRE(measure(t, { { 422237500, -85 }, { 422231250, -90 } }, now)
            == NXDN_TRUNK_FOLLOW);
    REQUIRE(t.nCand == 1);
    REQUIRE(nxdnTrunk_target(&t) == 422237500);

    /* The call there, named, on the site's RAN: learnt */
    now += 200;
    nxdnTrunk_traffic(&t, true, false, true, true, now);
    REQUIRE(nxdnTrunk_named(&t, 141, true, now) == NXDN_TRUNK_STAY);
    REQUIRE_FALSE(t.hunting);
    REQUIRE(t.learnt);
    REQUIRE(nxdnTrunk_channelHz(&t, 40) == 422237500);

    /* Over: back. The next time straight there */
    while (t.away) {
        now += 100;
        nxdnTrunk_traffic(&t, true, false, true, false, now);
        nxdnTrunk_tick(&t, now);
    }
    REQUIRE(nxdnTrunk_target(&t) == 422300000);
    REQUIRE(assign(t, 476, 141, 40, now) == NXDN_TRUNK_FOLLOW);
    REQUIRE(nxdnTrunk_target(&t) == 422237500);

    /* A new start on the same channel keeps what was learnt; another
     * site does not use it, and it is there again on coming back */
    nxdnTrunk_init(&t, 422300000);
    REQUIRE(nxdnTrunk_channelHz(&t, 40) == 422237500);
    nxdnTrunk_init(&t, 422200000);
    REQUIRE(nxdnTrunk_channelHz(&t, 40) == 0);
    nxdnTrunk_init(&t, 422300000);
    REQUIRE(nxdnTrunk_channelHz(&t, 40) == 422237500);
}

TEST_CASE("NXDN follower roams: each site its own channels, list control "
          "channels never tried",
          "[nxdn][trunk]")
{
    nxdnTrunk t;
    onq(t);
    /* Another site's control channel in the list: never a candidate */
    nxdnTrunk_addControl(&t, 422425000);
    long long now = 1000;

    REQUIRE(assign(t, 475, 141, 40, now) == NXDN_TRUNK_MEASURE);
    for (unsigned i = 0; i < t.nCand; i++)
        REQUIRE(t.cand[i] != 422425000);
    REQUIRE(measure(t, { { 422237500, -85 } }, now) == NXDN_TRUNK_FOLLOW);
    nxdnTrunk_traffic(&t, true, false, true, true, now + 200);
    REQUIRE(nxdnTrunk_named(&t, 141, true, now + 200) == NXDN_TRUNK_STAY);
    REQUIRE(nxdnTrunk_channelHz(&t, 40) == 422237500);
    unsigned known = t.nKnown;

    /* Moved to another site: the list stays, its channel 40 is not known,
     * and what is learnt there is its own */
    nxdnTrunk_moveCc(&t, 422425000);
    REQUIRE(t.nKnown == known);
    REQUIRE(nxdnTrunk_target(&t) == 422425000);
    REQUIRE_FALSE(t.away);
    REQUIRE(nxdnTrunk_channelHz(&t, 40) == 0);
    now += 5000;
    REQUIRE(assign(t, 475, 141, 40, now) == NXDN_TRUNK_MEASURE);
    REQUIRE(measure(t, { { 422312500, -80 } }, now) == NXDN_TRUNK_FOLLOW);
    nxdnTrunk_traffic(&t, true, false, true, true, now + 200);
    REQUIRE(nxdnTrunk_named(&t, 141, true, now + 200) == NXDN_TRUNK_STAY);
    REQUIRE(nxdnTrunk_channelHz(&t, 40) == 422312500);

    /* Back: the first site's again */
    nxdnTrunk_moveCc(&t, 422300000);
    REQUIRE(nxdnTrunk_channelHz(&t, 40) == 422237500);
    /* The site moved to is home now: quiet, it stays there (no going back
     * to where the radio was tuned) */
    nxdnTrunk_moveCc(&t, 422425000);
    REQUIRE(nxdnTrunk_tick(&t, now + 60000) == NXDN_TRUNK_STAY);
    REQUIRE(nxdnTrunk_target(&t) == 422425000);
}

TEST_CASE("NXDN follower tries only the list site's traffic channels",
          "[nxdn][trunk]")
{
    /* As the list gives them: each site its CC lines, then its TRUNK ones */
    nxdnTrunk t;
    memset(&t, 0, sizeof(t));
    nxdnTrunk_init(&t, 422200000);
    nxdnTrunk_setSite(&t, 1);
    nxdnTrunk_addControl(&t, 422200000);
    nxdnTrunk_addControl(&t, 422300000);
    nxdnTrunk_addKnown(&t, 422206250);
    nxdnTrunk_addKnown(&t, 422212500);
    nxdnTrunk_setSite(&t, 2);
    nxdnTrunk_addControl(&t, 422425000);
    nxdnTrunk_addKnown(&t, 422225000);
    nxdnTrunk_addKnown(&t, 422325000);
    long long now = 1000;

    auto has = [&t](uint32_t hz) {
        for (unsigned i = 0; i < t.nCand; i++)
            if (t.cand[i] == hz)
                return true;
        return false;
    };

    REQUIRE(assign(t, 475, 141, 40, now) == NXDN_TRUNK_MEASURE);
    REQUIRE(t.nCand == 2);
    REQUIRE(has(422206250));
    REQUIRE(has(422212500));

    nxdnTrunk_moveCc(&t, 422425000);
    now += 5000;
    REQUIRE(assign(t, 475, 141, 40, now) == NXDN_TRUNK_MEASURE);
    REQUIRE(t.nCand == 2);
    REQUIRE(has(422225000));
    REQUIRE(has(422325000));

    /* A control channel not in the list: all of them */
    nxdnTrunk_moveCc(&t, 422500000);
    now += 5000;
    REQUIRE(assign(t, 475, 141, 40, now) == NXDN_TRUNK_MEASURE);
    REQUIRE(t.nCand == 4);

    /* Starting again forgets the sites */
    nxdnTrunk_init(&t, 422200000);
    REQUIRE(t.nKnown == 0);
    REQUIRE(t.addingSite == 0);
}

TEST_CASE("NXDN follower moves on from the wrong frequencies", "[nxdn][trunk]")
{
    nxdnTrunk t;
    onq(t);
    long long now = 0;

    REQUIRE(assign(t, 16319, 603, 66, now) == NXDN_TRUNK_MEASURE);
    REQUIRE(measure(t,
                    { { 422637500, -80 },   /* Another control channel */
                      { 422312500, -84 },   /* Another call */
                      { 422437500, -86 },   /* The call, another site */
                      { 422500000, -88 },   /* Nothing decodes */
                      { 422406250, -89 },   /* Locked, no voice */
                      { 422412500, -90 } }, /* The call */
                    now)
            == NXDN_TRUNK_FOLLOW);
    REQUIRE(t.nCand == 6);
    REQUIRE(nxdnTrunk_target(&t) == 422637500);

    now += 100;
    nxdnTrunk_traffic(&t, true, true, true, false, now);
    REQUIRE(nxdnTrunk_tick(&t, now) == NXDN_TRUNK_FOLLOW);
    REQUIRE(nxdnTrunk_target(&t) == 422312500);

    now += 300;
    nxdnTrunk_traffic(&t, true, false, true, true, now);
    REQUIRE(nxdnTrunk_named(&t, 100, true, now) == NXDN_TRUNK_FOLLOW);
    REQUIRE(nxdnTrunk_target(&t) == 422437500);

    now += 300;
    nxdnTrunk_traffic(&t, true, false, false, true, now);
    REQUIRE(nxdnTrunk_named(&t, 603, false, now) == NXDN_TRUNK_FOLLOW);
    REQUIRE(nxdnTrunk_target(&t) == 422500000);

    now += NXDN_TRUNK_TRY_LOCK_MS + 10;
    REQUIRE(nxdnTrunk_tick(&t, now) == NXDN_TRUNK_FOLLOW);
    REQUIRE(nxdnTrunk_target(&t) == 422406250);

    /* Locked, no voice: the call ended; back */
    now += 100;
    nxdnTrunk_traffic(&t, true, false, true, false, now);
    now += NXDN_TRUNK_TRY_VOICE_MS;
    REQUIRE(nxdnTrunk_tick(&t, now) == NXDN_TRUNK_RETURN);
    REQUIRE_FALSE(t.away);

    /* Again, the call on the last one */
    now += 100;
    REQUIRE(assign(t, 16319, 603, 66, now) == NXDN_TRUNK_MEASURE);
    measure(t, { { 422412500, -90 } }, now);
    REQUIRE(nxdnTrunk_target(&t) == 422412500);
    now += 300;
    nxdnTrunk_traffic(&t, true, false, true, true, now);
    REQUIRE(nxdnTrunk_named(&t, 603, true, now) == NXDN_TRUNK_STAY);
    REQUIRE(nxdnTrunk_channelHz(&t, 66) == 422412500);

    /* The other control channel is no candidate any more, nor the
     * learnt frequency for another number */
    nxdnTrunk_leave(&t, now);
    now += NXDN_TRUNK_SKIP_MS + 1000;
    REQUIRE(assign(t, 1, 2, 70, now) == NXDN_TRUNK_MEASURE);
    REQUIRE(t.nCand == 16);
    for (unsigned i = 0; i < t.nCand; i++) {
        REQUIRE(t.cand[i] != 422637500);
        REQUIRE(t.cand[i] != 422412500);
    }

    /* None strong enough: stays on the control channel */
    REQUIRE(measure(t, {}, now) == NXDN_TRUNK_STAY);
    REQUIRE_FALSE(t.away);
    REQUIRE_FALSE(t.hunting);
}

TEST_CASE("NXDN follower: voice on the site's RAN, not named, is taken",
          "[nxdn][trunk]")
{
    nxdnTrunk t;
    onq(t);
    long long now = 0;
    REQUIRE(assign(t, 9, 10, 50, now) == NXDN_TRUNK_MEASURE);
    measure(t, { { 422537500, -90 } }, now);
    for (int i = 0; i < 20; i++) {
        now += 100;
        nxdnTrunk_traffic(&t, true, false, true, true, now);
        REQUIRE(nxdnTrunk_tick(&t, now) == NXDN_TRUNK_STAY);
    }
    REQUIRE_FALSE(t.hunting);
    REQUIRE(t.away);
    REQUIRE(nxdnTrunk_channelHz(&t, 50) == 0); /* Not learnt */
}

TEST_CASE("NXDN follower forgets a channel learnt wrong; red skips",
          "[nxdn][trunk]")
{
    nxdnTrunk t;
    onq(t);
    long long now = 0;
    REQUIRE(assign(t, 9, 10, 50, now) == NXDN_TRUNK_MEASURE);
    measure(t, { { 422537500, -90 } }, now);
    nxdnTrunk_traffic(&t, true, false, true, true, now + 100);
    REQUIRE(nxdnTrunk_named(&t, 10, true, now + 200) == NXDN_TRUNK_STAY);
    REQUIRE(nxdnTrunk_channelHz(&t, 50) == 422537500);
    nxdnTrunk_leave(&t, now + 300);

    /* Followed there again: another call: forgotten */
    now += NXDN_TRUNK_SKIP_MS + 1000;
    REQUIRE(assign(t, 9, 11, 50, now) == NXDN_TRUNK_FOLLOW);
    REQUIRE(nxdnTrunk_named(&t, 12, true, now + 300) == NXDN_TRUNK_RETURN);
    REQUIRE(nxdnTrunk_channelHz(&t, 50) == 0);

    /* Learnt and heard there, then another call on the channel at once:
     * kept */
    nxdnTrunk_leave(&t, now);
    now += NXDN_TRUNK_SKIP_MS + 1000;
    REQUIRE(assign(t, 9, 30, 52, now) == NXDN_TRUNK_MEASURE);
    measure(t, { { 422412500, -90 } }, now);
    REQUIRE(nxdnTrunk_named(&t, 30, true, now + 200) == NXDN_TRUNK_STAY);
    REQUIRE(nxdnTrunk_named(&t, 31, true, now + 700) == NXDN_TRUNK_RETURN);
    REQUIRE(nxdnTrunk_channelHz(&t, 52) == 422412500);

    /* Red: that call's assignments ignored while they go on */
    REQUIRE(assign(t, 9, 11, 50, now) == NXDN_TRUNK_MEASURE);
    measure(t, { { 422537500, -90 } }, now);
    REQUIRE(nxdnTrunk_leave(&t, now) == NXDN_TRUNK_RETURN);
    for (int i = 0; i < 10; i++) {
        now += 1000;
        REQUIRE(assign(t, 9, 11, 50, now) == NXDN_TRUNK_STAY);
    }
    now += NXDN_TRUNK_SKIP_MS + 1000;
    REQUIRE(assign(t, 9, 11, 50, now) == NXDN_TRUNK_MEASURE);
}

TEST_CASE("NXDN follower: a miss waits, empty channels rank lower",
          "[nxdn][trunk]")
{
    nxdnTrunk t;
    onq(t);
    long long now = 0;

    /* 422.3125 (next to the control channel) reads strongest but is empty;
     * the call is on 422.5125, weaker */
    REQUIRE(assign(t, 9, 10, 57, now) == NXDN_TRUNK_MEASURE);
    measure(t, { { 422312500, -104 }, { 422512500, -107 } }, now);
    REQUIRE(nxdnTrunk_target(&t) == 422312500);
    now += NXDN_TRUNK_TRY_LOCK_MS + 10;
    REQUIRE(nxdnTrunk_tick(&t, now) == NXDN_TRUNK_FOLLOW);
    REQUIRE(nxdnTrunk_target(&t) == 422512500);
    /* Another call there this time: not empty */
    now += 200;
    nxdnTrunk_traffic(&t, true, false, true, true, now);
    REQUIRE(nxdnTrunk_named(&t, 99, true, now) == NXDN_TRUNK_RETURN);

    /* Not found: its next assignments wait a moment */
    REQUIRE(assign(t, 9, 10, 57, now + 500) == NXDN_TRUNK_STAY);
    now += NXDN_TRUNK_RETRY_MS + 10;
    REQUIRE(assign(t, 9, 10, 57, now) == NXDN_TRUNK_MEASURE);

    /* The same levels: 422.3125, empty before, now after 422.5125 */
    measure(t, { { 422312500, -104 }, { 422512500, -107 } }, now);
    REQUIRE(nxdnTrunk_target(&t) == 422512500);

    /* None strong enough also waits */
    nxdnTrunk_leave(&t, now);
    now += NXDN_TRUNK_SKIP_MS + 1000;
    REQUIRE(assign(t, 9, 20, 58, now) == NXDN_TRUNK_MEASURE);
    REQUIRE(measure(t, {}, now) == NXDN_TRUNK_STAY);
    REQUIRE(assign(t, 9, 20, 58, now + 500) == NXDN_TRUNK_STAY);
}

TEST_CASE("NXDN follower tries only candidates near the strongest",
          "[nxdn][trunk]")
{
    nxdnTrunk t;
    onq(t);
    REQUIRE(assign(t, 2765, 100, 77, 0) == NXDN_TRUNK_MEASURE);
    measure(t,
            { { 422606250, -79 },
              { 422612500, -79 },
              { 422600000, -80 },
              { 422237500, -101 },
              { 422406250, -101 } },
            0);
    REQUIRE(t.nCand == 3);
}

TEST_CASE("NXDN follower with direct frequency assignment", "[nxdn][trunk]")
{
    nxdnTrunk t;
    memset(&t, 0, sizeof(t));
    nxdnTrunk_init(&t, 451000000);
    uint8_t msg[19];
    nxdnCcMsg m;

    /* 400 MHz base, 1.25 kHz steps */
    siteInfo(0x55, 0, 0, msg, (1u << 23) | (2u << 21) | (3u << 18));
    nxdnTrunk_parse(msg, false, &m);
    nxdnTrunk_control(&t, &m, 1, 0);
    REQUIRE(t.dfa);

    memset(msg, 0, sizeof(msg));
    msg[0] = NXDN_MSG_VCALL_ASSGN;
    putField(msg, 24, 16, 3);
    putField(msg, 40, 16, 4);
    putField(msg, 64, 16, 40810); /* OFN */
    nxdnTrunk_parse(msg, true, &m);
    REQUIRE(m.channel == 40810);
    REQUIRE(nxdnTrunk_control(&t, &m, 1, 0) == NXDN_TRUNK_FOLLOW);
    REQUIRE(nxdnTrunk_target(&t) == 400000000u + 40810u * 1250u);
}

#include "protocols/NXDN/NxdnCrypt.h"
#include "protocols/NXDN/NxdnTx.h"
#include "protocols/DMR/DmrTx.h"

TEST_CASE("NXDN transmitter: a call through the modulator is received",
          "[nxdn][tx]")
{
    struct nxdnTxCall c = { true, 4321, 77, 5 };
    std::vector<uint8_t> bits(384), vch(4 * NXDN_VCH_BITS), sent;
    std::vector<uint8_t> all;
    std::mt19937 rng(9);

    for (int i = 0; i < NXDN_TX_HEADERS; i++) {
        nxdnTx_headerFrame(bits.data(), &c);
        all.insert(all.end(), bits.begin(), bits.end());
    }
    for (unsigned f = 0; f < 12; f++) {
        for (auto &b : vch)
            b = (uint8_t)(rng() & 1);
        sent.insert(sent.end(), vch.begin(), vch.end());
        nxdnTx_voiceFrame(bits.data(), &c, f % 4, vch.data());
        all.insert(all.end(), bits.begin(), bits.end());
    }
    nxdnTx_endFrame(bits.data(), &c);
    all.insert(all.end(), bits.begin(), bits.end());

    /* Lead-in of idle symbols, then the call, then a tail */
    struct nxdnMod m;
    nxdnMod_init(&m, 3000.0f, false);
    std::vector<uint8_t> lead(4 * 192, 0), tail(4 * 192, 0);
    std::vector<uint8_t> stream = lead;
    stream.insert(stream.end(), all.begin(), all.end());
    stream.insert(stream.end(), tail.begin(), tail.end());
    std::vector<int16_t> samples;
    int16_t out[NXDN_MOD_SAMPLES];
    for (size_t i = 0; i + 192 <= stream.size(); i += 192) {
        nxdnMod_period(&m, &stream[i], out);
        samples.insert(samples.end(), out, out + NXDN_MOD_SAMPLES);
    }

    Rx rx;
    rx.run(samples);
    REQUIRE(rx.count(NXDN_CALL_START) >= 1);
    REQUIRE(rx.count(NXDN_CALL_END) == 1);
    nxdnCall got = rx.last(NXDN_CALL_START);
    REQUIRE(got.ids);
    REQUIRE(got.group);
    REQUIRE(got.src == 4321);
    REQUIRE(got.dst == 77);
    REQUIRE(got.ranKnown);
    REQUIRE(got.ran == 5);
    REQUIRE(rx.voice.size() == sent.size());
    REQUIRE(bitErrors(rx.voice, sent) == 0);
}

TEST_CASE("NXDN transmitter: silence is DMR's AMBE+2 silence frame",
          "[nxdn][tx]")
{
    uint8_t vch[4 * NXDN_VCH_BITS], three[216];
    nxdnTx_silence(vch);
    dmrTx_silence(three);
    for (unsigned i = 0; i < 4; i++)
        REQUIRE(memcmp(&vch[i * NXDN_VCH_BITS], three, NXDN_VCH_BITS) == 0);
}

TEST_CASE("NXDN receiver follows the DC wandering within frames",
          "[nxdn][link]")
{
    /*
     * The C62's discriminator DC moves within a frame's 80 ms: a DC taken
     * from the FSW alone left a few hundred bit errors here
     */
    Call c = { 2001, 100, true, 0, NXDN_CIPHER_NONE };
    std::vector<uint8_t> sent;
    auto s = modulate(callBits(c, 4, &sent), 7777, 0, 3000, 0, 150, false);
    for (size_t n = 0; n < s.size(); n++) {
        double v = s[n] + 900.0 * std::sin(2 * M_PI * 10.0 * n / 48000.0);
        s[n] = (int16_t)std::max(-32768.0, std::min(32767.0, v));
    }
    Rx rx;
    rx.run(s);
    REQUIRE(rx.count(NXDN_CALL_START) == 1);
    REQUIRE(rx.voice.size() == sent.size());
    REQUIRE(bitErrors(rx.voice, sent) <= sent.size() / 100);
}

TEST_CASE("NXDN receiver keeps the polarity of a decoded frame", "[nxdn][link]")
{
    /* A call decodes the right way up: the search no longer looks for the
     * FSW upside down, which noise matched now and then */
    Call c = { 2001, 100, true, 0, NXDN_CIPHER_NONE };
    Rx rx;
    rx.run(modulate(callBits(c, 2, nullptr), 3000, 0, 3000, 0, 150, false));
    REQUIRE(rx.count(NXDN_CALL_START) == 1);
    REQUIRE(rx.link.demod.polarityKnown);
    REQUIRE_FALSE(rx.link.demod.inverted);

    /* Kept through a retune */
    nxdnLink_reset(&rx.link);
    REQUIRE(rx.link.demod.polarityKnown);
    REQUIRE_FALSE(rx.link.demod.inverted);

    /* The same call upside down is not taken */
    rx.run(modulate(callBits(c, 2, nullptr), 3000, 0, 3000, 0, 150, true));
    REQUIRE(rx.count(NXDN_CALL_START) == 1);
}

TEST_CASE("NXDN Location ID text: system and site code, category if set",
          "[nxdn][status]")
{
    char t[40];

    /* Not heard: nothing */
    REQUIRE_FALSE(nxdnStatus_locationText(t, sizeof(t), 0));
    REQUIRE(t[0] == '\0');

    /* 0x0102CA: category 0, system code 16, site code 714 */
    REQUIRE(nxdnStatus_locationText(t, sizeof(t), 0x0102CA));
    REQUIRE(std::string(t) == "Sys 16  Site 714");

    /* Largest system and site code */
    REQUIRE(nxdnStatus_locationText(t, sizeof(t), 0x3FFFFF));
    REQUIRE(std::string(t) == "Sys 1023  Site 4095");

    /* Category 2 */
    REQUIRE(nxdnStatus_locationText(t, sizeof(t), (2u << 22) | (5u << 12) | 7));
    REQUIRE(std::string(t) == "Cat 2  Sys 5  Site 7");

    /* Cut short, not overrun */
    char small[8];
    REQUIRE(nxdnStatus_locationText(small, sizeof(small), 0x0102CA));
    REQUIRE(std::strlen(small) == 7);
}

/*
 * NXDN96: the same frames at 4800 symbols/s. The speech of a call with the
 * half rate vocoder is in the first and third frame of a superframe; the
 * others carry two FACCH1 or are idle (NXDN TS 1-B 4.1.2.1)
 */
namespace
{

const uint8_t LICH_FACCH = (NXDN_RFCT_RDCH << 6) | (NXDN_FCT_SACCH_SS << 4)
                         | (NXDN_STEAL_FACCH << 2);
const uint8_t LICH_IDLE = (NXDN_RFCT_RDCH << 6) | (NXDN_FCT_SACCH_IDLE << 4);

struct Rx96 : Rx {
    Rx96()
    {
        nxdnLink_setRate(&link, NXDN_RATE_96);
    }
};

enum Style { FACCH, IDLE, FULL_RATE };

std::vector<uint8_t> callBits96(const Call &c, int superframes, Style style,
                                std::vector<uint8_t> *voiceSent,
                                bool header = true, bool release = true)
{
    std::mt19937 rng(5);
    std::vector<uint8_t> bits;
    uint8_t msg[10], sacch[4];
    vcallMessage(c, msg);
    msg[2] |= (style == FULL_RATE) ? 3 : 2; /* Transmission mode */

    auto add = [&](const std::vector<uint8_t> &f) {
        bits.insert(bits.end(), f.begin(), f.end());
    };
    if (header) {
        sacchOf(NXDN_SR_SINGLE, c.ran, nullptr, 0, sacch);
        add(frame(LICH_HEADER, sacch, msg, nullptr));
    }
    static const uint8_t sr[4] = { NXDN_SR_1_4, NXDN_SR_2_4, NXDN_SR_3_4,
                                   NXDN_SR_4_4 };
    for (int s = 0; s < superframes; s++) {
        for (unsigned part = 0; part < 4; part++) {
            sacchOf(sr[part], c.ran, msg, part, sacch);
            uint8_t vch[4 * NXDN_VCH_BITS];
            for (auto &b : vch)
                b = (uint8_t)(rng() & 1);
            if (part % 2 == 0 || style == FULL_RATE) {
                if (voiceSent)
                    voiceSent->insert(voiceSent->end(), vch, vch + sizeof(vch));
                add(frame(LICH_VOICE, sacch, nullptr, vch));
            } else if (style == FACCH) {
                add(frame(LICH_FACCH, sacch, msg, nullptr));
            } else {
                add(frame(LICH_IDLE, sacch, nullptr, vch));
            }
        }
    }
    if (release) {
        uint8_t rel[10] = { NXDN_MSG_TX_REL };
        sacchOf(NXDN_SR_SINGLE, c.ran, nullptr, 0, sacch);
        add(frame(LICH_HEADER, sacch, rel, nullptr));
    }
    return bits;
}

std::vector<int16_t> modulate96(const std::vector<uint8_t> &bits, int lead,
                                double ppm, double outer, double dc,
                                double noise, bool invert, unsigned seed = 3)
{
    return modulate(bits, lead, ppm, outer, dc, noise, invert, seed, 4800.0);
}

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

} // namespace

TEST_CASE("NXDN96 call received from the discriminator", "[nxdn][link][96]")
{
    Call c = { 2001, 100, true, 9, NXDN_CIPHER_NONE };

    /* Timing between samples, clock error, deviation 40 % low and 30 % high
     * (outer 3000 here, whatever it is in Hz), DC, noise, polarity */
    struct Case {
        int lead;
        double ppm, outer, dc, noise;
        bool invert;
    } cases[] = {
        { 7777, 0, 3000, 0, 0, false },     { 7778, 0, 3000, 0, 0, false },
        { 7779, 0, 3000, 0, 0, false },     { 7780, 0, 3000, 0, 0, true },
        { 5001, 60, 3000, 700, 150, false }, { 5002, -60, 1800, -500, 100, true },
        { 5003, 30, 3900, 900, 300, false }, { 5000, 0, 3000, 0, 450, false },
    };

    for (Style style : { FACCH, IDLE }) {
        for (const auto &k : cases) {
            std::vector<uint8_t> sent;
            Rx96 rx;
            rx.run(modulate96(callBits96(c, 6, style, &sent), k.lead, k.ppm,
                              k.outer, k.dc, k.noise, k.invert));

            INFO("style " << style << " lead " << k.lead << " ppm " << k.ppm
                          << " outer " << k.outer << " noise " << k.noise);
            REQUIRE(rx.count(NXDN_CALL_START) == 1);
            REQUIRE(rx.count(NXDN_CALL_END) == 1);
            nxdnCall s = rx.last(NXDN_CALL_START);
            REQUIRE(s.ids);
            REQUIRE_FALSE(s.lateEntry);
            REQUIRE_FALSE(s.fullRate);
            REQUIRE(s.src == 2001);
            REQUIRE(s.dst == 100);
            REQUIRE(s.ran == 9);
            REQUIRE(rx.link.demod.inverted == k.invert);

            /* Only the voice frames give speech, each at its scrambler
             * position: 0 to 3 and 8 to 11 (TS 1-D 5.4.4.1) */
            REQUIRE(rx.voice.size() == sent.size());
            REQUIRE(bitErrors(rx.voice, sent) <= sent.size() / 200);
            unsigned n = 0;
            for (const auto &e : rx.events)
                if (e.type == NXDN_EV_VOICE) {
                    REQUIRE(e.u.voice.frames == 4);
                    REQUIRE_FALSE(e.u.voice.fullRate);
                    REQUIRE(e.u.voice.pos == ((n++ % 2) ? 8 : 0));
                }
        }
    }
}

TEST_CASE("NXDN96 timing between samples costs no more than on them",
          "[nxdn][link][96]")
{
    /* The symbol error of a clean signal, its centres at each eighth of a
     * 24 kHz sample: without interpolation it is several times larger half
     * way between two samples */
    Call c = { 2001, 100, true, 9, NXDN_CIPHER_NONE };
    auto bits = callBits96(c, 4, FACCH, nullptr, true, false);
    for (int eighth = 0; eighth < 8; eighth++) {
        /* A run of symbols delayed by a part of one */
        auto s = modulate(bits, 0, 0, 3000, 0, 0, false, 3, 4800.0);
        std::vector<int16_t> d(s.size());
        double f = eighth / 4.0; /* 48 kHz samples */
        size_t whole = (size_t)f;
        double r = f - (double)whole;
        for (size_t i = whole + 1; i < s.size(); i++)
            d[i] = (int16_t)std::lround(s[i - whole] * (1 - r)
                                        + s[i - whole - 1] * r);
        Rx96 rx;
        rx.run(d);
        INFO("eighth " << eighth << " error " << rx.link.error);
        REQUIRE(rx.link.goodFrames >= 17);
        REQUIRE(rx.link.error < 0.05f);
    }
}

TEST_CASE("NXDN96 call joined late", "[nxdn][link][96]")
{
    Call c = { 77, 17, true, 17, NXDN_CIPHER_NONE };
    for (Style style : { FACCH, IDLE }) {
        Rx96 rx;
        rx.run(modulate96(callBits96(c, 3, style, nullptr, false), 5000, 0, 3000,
                          0, 100, false));
        REQUIRE(rx.count(NXDN_CALL_START) == 1);
        nxdnCall u = rx.last(NXDN_CALL_UPDATE);
        REQUIRE(u.ids);
        REQUIRE(u.lateEntry);
        REQUIRE(u.src == 77);
        REQUIRE(u.dst == 17);
        REQUIRE(u.ran == 17);
        REQUIRE_FALSE(u.fullRate);
        REQUIRE(rx.count(NXDN_CALL_END) == 1);
    }
}

TEST_CASE("NXDN96 call survives a fade, ends without a release",
          "[nxdn][link][96]")
{
    /* 200 ms lost in a call of 1.5 s: the same time as NXDN48 rides out */
    Call c = { 2001, 100, true, 9, NXDN_CIPHER_NONE };
    auto s = modulate96(callBits96(c, 9, FACCH, nullptr, true, false), 3000, 0,
                        3000, 0, 100, false);
    std::mt19937 rng(17);
    std::normal_distribution<double> gauss(0.0, 2500.0);
    for (size_t n = 30000; n < 30000 + 9600; n++)
        s[n] = (int16_t)std::max(-32768.0, std::min(32767.0, gauss(rng)));
    s.resize(s.size() + 48000, 0);
    Rx96 rx;
    rx.run(s);
    REQUIRE(rx.count(NXDN_CALL_START) == 1);
    REQUIRE(rx.count(NXDN_CALL_END) == 1);
}

TEST_CASE("NXDN96 full rate vocoder call is marked", "[nxdn][link][96]")
{
    Call c = { 2001, 100, true, 9, NXDN_CIPHER_NONE };
    for (bool header : { true, false }) {
        std::vector<uint8_t> sent;
        Rx96 rx;
        rx.run(modulate96(callBits96(c, 3, FULL_RATE, &sent, header), 5000, 0,
                          3000, 0, 100, false));
        REQUIRE(rx.count(NXDN_CALL_START) == 1);
        REQUIRE(rx.voice.size() == sent.size());
        unsigned n = 0;
        for (const auto &e : rx.events)
            if (e.type == NXDN_EV_VOICE) {
                /* Joined late: known from the second frame's voice */
                REQUIRE(e.u.voice.fullRate == (header || n > 0));
                n++;
            }
        REQUIRE(n == 12);
    }
}

TEST_CASE("NXDN96 frames of the conformance test specification",
          "[nxdn][link][96]")
{
    /*
     * NXDN TS 2-B version 1.2, table 6.7-12 (9600 bit/s, half rate vocoder),
     * pattern 7 to 9: LICH, SACCH and payload of the six frames of a call,
     * scrambled as sent
     */
    static const char *const fsw = "CDF59";
    struct Frames {
        uint16_t src, dst;
        uint8_t ran;
        const char *frame[6];
    } calls[] = {
#define V_EHR "4CAADE8B26E4F28288C68A7429A4ECD00822" \
              "CEA2FC018CECDA0AA0EE8A7E2B26CCF88A08"
#define F_7 "CAA6212C1A29AAB2CA0D202E90183A86698A" \
            "48AE03A6B021823AE2252024929A1AAEEBA0"
#define R_7 "8A1661281A28ACB08A8D20EEE02032846C8A" \
            "081E43A2B0208438A2A520E4E2A212ACEEA0"
#define F_8 "DE2E200F0B68EE408331B6EAD509A306CD8A" \
            "5C260285A160C6C8AB19B6E0D78B832E4FA0"
#define R_8 "9E9E600B0B69E842C3B1B62AA531AB04C88A" \
            "1C964281A161C0CAEB99B620A7B38B2C4AA0"
#define F_9 "DE2A222F08206AC2A314B4E295292346899A" \
            "5C2200A5A228424A8B3CB4E897AB036E0BB0"
#define R_9 "9E9A622B08216CC0E394B422E5112B448C9A" \
            "1C9240A1A2294448CBBCB428E7930B6C0EB0"
        { 1, 1, 1,
          { "DD7D" "63C2B42E2A8A2A1" F_7, "D5DF" "CFA0A6E8A2356E8" V_EHR,
            "D57F" "CFD9F2EB1B08683" F_7, "D5DF" "63A1B4A81A8E280" V_EHR,
            "D57F" "4288302B02D07E2" F_7, "DD7D" "63C2B42E2A8A2A1" R_7 } },
        { 0x7FF8, 0x7FF8, 32,
          { "DD7D" "21C0A808230E491" F_8, "D5DF" "8DA2BACEABB10D8" V_EHR,
            "D57F" "8C519F5D77A4877" F_8, "D5DF" "21318F9F9162937" V_EHR,
            "D57F" "0888A88C0B048F9" F_8, "DD7D" "21C0A808230E491" R_8 } },
        { 0xFFEF, 0xFFEF, 63,
          { "DD7D" "6980A8CB3A124E0" F_9, "D5DF" "C5E2BA0DB2AD0A9" V_EHR,
            "D57F" "EC598D8EA9A0046" F_9, "D5DF" "697B6974C16490E" V_EHR,
            "D57F" "48D8384F3A02DE0" F_9, "DD7D" "6980A8CB3A124E0" R_9 } },
    };

    unsigned pattern = 7;
    for (const auto &k : calls) {
        std::vector<uint8_t> bits;
        for (const char *f : k.frame) {
            auto b = hexBits(std::string(fsw) + f);
            REQUIRE(b.size() == 384);
            bits.insert(bits.end(), b.begin(), b.end());
        }
        Rx96 rx;
        rx.run(modulate96(bits, 4000, 0, 3000, 0, 50, false));
        INFO("pattern " << pattern++);
        REQUIRE(rx.count(NXDN_CALL_START) == 1);
        REQUIRE(rx.count(NXDN_CALL_END) == 1);
        nxdnCall s = rx.last(NXDN_CALL_START);
        INFO("src " << s.src << " dst " << s.dst << " ran " << (int)s.ran);
        REQUIRE(s.ids);
        REQUIRE(rx.link.goodFrames == 6);
        REQUIRE_FALSE(s.fullRate);
        /* Two frames of tone, the vocoder frame of TS 1-A 7.2.1.1 */
        auto tone = hexBits("CEA8FE83ACC458200A");
        REQUIRE(rx.voice.size() == 8 * NXDN_VCH_BITS);
        for (unsigned v = 0; v < 8; v++)
            REQUIRE(memcmp(&rx.voice[v * NXDN_VCH_BITS], tone.data(),
                           NXDN_VCH_BITS) == 0);
        REQUIRE(s.src == k.src);
        REQUIRE(s.dst == k.dst);
        REQUIRE(s.ran == k.ran);
    }
}

TEST_CASE("NXDN at the other rate gives no call", "[nxdn][link][96]")
{
    /* A minute of calls of each rate on a receiver of the other, with the
     * deviation of their channels (1050 and 2400 Hz) and noise */
    Call c = { 2001, 100, true, 9, NXDN_CIPHER_NONE };
    auto slow = callBits(c, 45, nullptr);
    auto fast = callBits96(c, 90, FACCH, nullptr);
    for (unsigned seed = 1; seed <= 4; seed++) {
        Rx96 on96;
        on96.run(modulate(slow, 3000, 0, 1500, 0, 80, false, seed));
        INFO("seed " << seed);
        REQUIRE(on96.count(NXDN_CALL_START) == 0);
        Rx on48;
        on48.run(modulate96(fast, 3000, 0, 3400, 0, 80, false, seed));
        REQUIRE(on48.count(NXDN_CALL_START) == 0);
    }
}

TEST_CASE("NXDN96 receiver does not lock onto noise", "[nxdn][link][96]")
{
    std::mt19937 rng(8);
    std::normal_distribution<double> gauss(0.0, 3000.0);
    std::vector<int16_t> s(48000 * 60);
    for (auto &v : s)
        v = (int16_t)std::max(-32768.0, std::min(32767.0, gauss(rng)));
    Rx96 rx;
    rx.run(s);
    REQUIRE(rx.count(NXDN_CALL_START) == 0);
}

TEST_CASE("NXDN96 control channel is read", "[nxdn][trunk][96]")
{
    /* TS 2-B table 6.7-1: a CAC frame with SITE_INFO, repeated */
    auto f = hexBits("CDF59" "5D77"
                     "FAC8A071EA80685826A6988AAC2AAB8F1082303"
                     "FA0A38282932600A008A21643D2AA430A2C1"
                     "758A08" "5775FD");
    REQUIRE(f.size() == 384);
    std::vector<uint8_t> bits;
    for (int i = 0; i < 25; i++)
        bits.insert(bits.end(), f.begin(), f.end());
    Rx96 rx;
    rx.run(modulate96(bits, 3000, 0, 3000, 200, 150, false));
    REQUIRE(rx.control.size() == 25);
    for (const auto &m : rx.control)
        REQUIRE((m[0] & 0x3F) == NXDN_MSG_SITE_INFO);
}

TEST_CASE("NXDN rate: changed, and kept through a reset", "[nxdn][link][96]")
{
    Call c = { 2001, 100, true, 9, NXDN_CIPHER_NONE };
    Rx rx;
    REQUIRE(rx.link.demod.rate == NXDN_RATE_48);
    rx.run(modulate(callBits(c, 1, nullptr), 3000, 0, 3000, 0, 100, true));
    REQUIRE(rx.count(NXDN_CALL_START) == 1);
    nxdnLink_setRate(&rx.link, NXDN_RATE_96);
    nxdnLink_reset(&rx.link);
    REQUIRE(rx.link.demod.rate == NXDN_RATE_96);
    REQUIRE(rx.link.demod.polarityKnown); /* The receiver's, at any rate */
    rx.run(modulate96(callBits96(c, 2, FACCH, nullptr), 3000, 0, 3000, 0, 100,
                      true));
    REQUIRE(rx.count(NXDN_CALL_START) == 2);
    nxdnLink_setRate(&rx.link, NXDN_RATE_48);
    rx.run(modulate(callBits(c, 1, nullptr), 3000, 0, 3000, 0, 100, true));
    REQUIRE(rx.count(NXDN_CALL_START) == 3);
}

/*
 * The NXDN96 transmitter (NxdnTx.c) to our receiver, a call as
 * OpMode_NXDN.cpp sends it. NxdnTx.c's frames are checked against the
 * standard's in nxdn_tx.cpp
 */
namespace
{

std::vector<int16_t> transmit96(const struct nxdnTxCall &c, int superframes,
                                std::vector<uint8_t> *voice, bool release,
                                double noise, float outer = 3000.0f,
                                uint16_t key = 0)
{
    std::mt19937 rng(21);
    std::normal_distribution<double> gauss(0.0, 1.0);
    struct nxdnMod m;
    nxdnMod_init(&m, outer, true);
    std::vector<int16_t> out;
    std::vector<uint8_t> f(384), vch(4 * NXDN_VCH_BITS);

    auto quiet = [&](size_t n) {
        for (size_t i = 0; i < n; i++)
            out.push_back((int16_t)(noise * gauss(rng)));
    };
    auto period = [&]() {
        int16_t s[NXDN_MOD_SAMPLES];
        nxdnMod_period(&m, f.data(), s);
        for (int16_t v : s)
            out.push_back((int16_t)std::max(
                -32768.0,
                std::min(32767.0, std::round(v + noise * gauss(rng)))));
    };

    quiet(4801);
    for (int i = NXDN_TX_LEAD_96; i > 0; i--) {
        nxdnTx_idle(&f[0]);
        if (i == 1)
            nxdnTx_preamble(&f[192]);
        else
            nxdnTx_idle(&f[192]);
        period();
    }
    for (int i = 0; i < NXDN_TX_HEADERS; i++) {
        nxdnTx_headerFrame(f.data(), &c);
        period();
    }
    for (unsigned part = 0; part < 4u * superframes; part++) {
        if (nxdnTx_hasVoice(&c, part % 4)) {
            for (auto &b : vch)
                b = (uint8_t)(rng() & 1);
            if (voice)
                voice->insert(voice->end(), vch.begin(), vch.end());
            /* The scrambler on 49 bits of each frame, at its position */
            for (unsigned v = 0; v < 4 && key != 0; v++)
                nxdnCrypt_frame(key, part % 4 * 4 + v,
                                (char *)&vch[v * NXDN_VCH_BITS]);
            nxdnTx_voiceFrame(f.data(), &c, part % 4, vch.data());
        } else {
            nxdnTx_facchFrame(f.data(), &c, part % 4);
        }
        period();
    }
    if (release) {
        nxdnTx_endFrame(f.data(), &c);
        period();
        nxdnTx_idle(&f[0]);
        nxdnTx_idle(&f[192]);
        period();
    }
    quiet(24000);
    return out;
}

} // namespace

TEST_CASE("NXDN96 transmitter: a call through the modulator is received",
          "[nxdn][tx][96]")
{
    struct Case {
        struct nxdnTxCall c;
        double noise;
        float outer;
    } cases[] = {
        { { true, 4321, 77, 5, true }, 0, 3000 },
        { { true, 4321, 77, 5, true }, 300, 3000 },
        { { true, 65519, 65519, 63, true }, 450, 3000 },
        { { false, 1, 2, 0, true }, 450, -3000 },
        /* As the C62 modulates: inverted, its peaks at full scale */
        { { true, 4321, 77, 5, true }, 0, -21715.2f },
    };
    for (const auto &k : cases) {
        std::vector<uint8_t> sent;
        Rx96 rx;
        rx.run(transmit96(k.c, 8, &sent, true, k.noise, k.outer));
        INFO("src " << k.c.src << " noise " << k.noise << " outer "
                    << k.outer);
        REQUIRE(rx.count(NXDN_CALL_START) == 1);
        REQUIRE(rx.count(NXDN_CALL_END) == 1);
        nxdnCall got = rx.last(NXDN_CALL_START);
        REQUIRE(got.ids);
        REQUIRE_FALSE(got.lateEntry);
        REQUIRE_FALSE(got.fullRate);
        REQUIRE(got.group == k.c.group);
        REQUIRE(got.src == k.c.src);
        REQUIRE(got.dst == k.c.dst);
        REQUIRE(got.ran == k.c.ran);
        REQUIRE(got.cipher == NXDN_CIPHER_NONE);
        /* 80 ms of speech in each 80 ms: all of it, once, in order */
        REQUIRE(sent.size() == 8 * 2 * 4 * NXDN_VCH_BITS);
        REQUIRE(rx.voice.size() == sent.size());
        REQUIRE(bitErrors(rx.voice, sent) <= sent.size() / 200);

        /* Its TX_REL ends the call, not a timeout: with the noise after it
         * cut to 20 ms it has ended too */
        auto s = transmit96(k.c, 2, nullptr, true, k.noise, k.outer);
        s.resize(s.size() - 24000 + 960);
        Rx96 cut;
        cut.run(s);
        REQUIRE(cut.count(NXDN_CALL_END) == 1);
    }
}

TEST_CASE("NXDN96 transmitter: a call without its release ends, one cut off "
          "at its start is joined late",
          "[nxdn][tx][96]")
{
    struct nxdnTxCall c = { true, 4321, 77, 5, true };
    Rx96 rx;
    rx.run(transmit96(c, 3, nullptr, false, 100));
    REQUIRE(rx.count(NXDN_CALL_START) == 1);
    REQUIRE(rx.count(NXDN_CALL_END) == 1);

    /* From within the first superframe */
    auto s = transmit96(c, 4, nullptr, true, 100);
    s.erase(s.begin(), s.begin() + 4801 + 6 * NXDN_MOD_SAMPLES);
    Rx96 late;
    late.run(s);
    nxdnCall got = late.last(NXDN_CALL_END);
    REQUIRE(got.ids);
    REQUIRE(got.lateEntry);
    REQUIRE(got.src == 4321);
    REQUIRE(got.dst == 77);
    REQUIRE(got.ran == 5);
}

TEST_CASE("NXDN96 transmitter: scrambled voice at the positions it is "
          "descrambled at",
          "[nxdn][tx][96]")
{
    /*
     * The radio itself sends clear speech only. Voice scrambled by the
     * standard's positions (TS 1-D 5.4.4.1: they run on over the frames
     * without voice) comes out of our receiver's positions as it went in.
     * The frames' first 49 bits stand for the vocoder's here
     */
    struct nxdnTxCall c = { true, 4321, 77, 5, true };
    std::vector<uint8_t> clear;
    Rx96 rx;
    rx.run(transmit96(c, 4, &clear, true, 0, 3000.0f, 1234));
    REQUIRE(rx.voice.size() == clear.size());
    REQUIRE(bitErrors(rx.voice, clear) > clear.size() / 5);
    size_t at = 0;
    for (const auto &e : rx.events) {
        if (e.type != NXDN_EV_VOICE)
            continue;
        REQUIRE(e.u.voice.pos != 0xFF);
        for (unsigned v = 0; v < 4; v++, at += NXDN_VCH_BITS)
            nxdnCrypt_frame(1234, e.u.voice.pos + v, (char *)&rx.voice[at]);
    }
    REQUIRE(rx.voice == clear);
}

TEST_CASE("NXDN transmitter: a receiver of the other rate hears no call",
          "[nxdn][tx][96]")
{
    struct nxdnTxCall c = { true, 4321, 77, 5, true };
    Rx on48;
    on48.run(transmit96(c, 25, nullptr, true, 80));
    REQUIRE(on48.count(NXDN_CALL_START) == 0);
}
