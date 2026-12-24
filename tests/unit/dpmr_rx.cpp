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
#include "protocols/DPMR/DpmrCoding.h"
#include "protocols/DPMR/DpmrLink.h"
#include "protocols/DPMR/DpmrStatus.h"
#include "protocols/DPMR/DpmrVoice.h"
#include "protocols/NXDN/NxdnCoding.h"
#include "protocols/NXDN/NxdnCrypt.h"
#include "protocols/NXDN/NxdnLink.h"
#include "protocols/P25/P25Coding.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace
{

using Bits = std::vector<uint8_t>;

void append(Bits &to, const uint8_t *from, size_t n)
{
    to.insert(to.end(), from, from + n);
}

void appendWord(Bits &to, uint64_t word, unsigned n)
{
    uint8_t b[64];
    dpmr_putBits(word, n, b);
    append(to, b, n);
}

uint64_t word(const uint8_t *bits, unsigned n)
{
    uint64_t v = 0;
    for (unsigned i = 0; i < n; i++)
        v = (v << 1) | bits[i];
    return v;
}

/* From hexadecimal digits, four bits each */
Bits hexBits(const std::string &hex)
{
    Bits b;
    for (char c : hex)
        appendWord(b, (uint64_t)std::stoi(std::string(1, c), nullptr, 16), 4);
    return b;
}

/*
 * Speech in AMBE+2 3600x2450 frames: 49 bits whose pitch and gain wander as
 * speech's do, the rest random, scrambled with a key if not 0; then their
 * code words, laid out as DMR's (the first a Golay(24,12) word, the second a
 * Golay(23,12) one under a sequence from the first's data)
 */
struct Speech {
    std::mt19937 rng;
    int pitch = 6, gain = 8;
    std::vector<std::string> sent; /* The 49 bits, before scrambling */

    explicit Speech(unsigned seed) : rng(seed)
    {
    }

    static int wander(std::mt19937 &rng, int v)
    {
        v += (int)(rng() % 7) - 3;
        return std::max(0, std::min(14, v));
    }

    Bits frame(uint16_t key, unsigned pos)
    {
        char d[49];
        for (auto &b : d)
            b = (char)(rng() & 1);
        pitch = wander(rng, pitch);
        gain = wander(rng, gain);
        for (int i = 0; i < 4; i++) {
            d[i] = (char)((pitch >> (3 - i)) & 1);
            d[8 + i] = (char)((gain >> (3 - i)) & 1);
        }
        sent.emplace_back(d, d + 49);
        nxdnCrypt_frame(key, pos, d);

        dmrAmbeFrame fr;
        memset(fr, 0, sizeof(fr));
        unsigned u0 = 0, u1 = 0;
        for (int i = 0; i < 12; i++) {
            u0 = (u0 << 1) | (unsigned)d[i];
            u1 = (u1 << 1) | (unsigned)d[12 + i];
        }
        uint32_t c0 = p25_golay24Encode((uint16_t)u0);
        uint32_t c1 = p25_golay24Encode((uint16_t)u1) >> 1;
        for (int i = 0; i < 24; i++)
            fr[0][i] = (char)((c0 >> i) & 1);
        unsigned pr = 16 * u0;
        for (int i = 22; i >= 0; i--) {
            pr = (173 * pr + 13849) % 65536;
            fr[1][i] = (char)(((c1 >> i) & 1) ^ (pr / 32768));
        }
        for (int i = 0; i < 11; i++)
            fr[2][10 - i] = d[24 + i];
        for (int i = 0; i < 14; i++)
            fr[3][13 - i] = d[35 + i];
        Bits b(72);
        dmrVoice_packFrame(fr, b.data());
        return b;
    }

    /* The 49 bits of a frame received without errors */
    static std::string read(const uint8_t *bits, uint16_t key, unsigned pos)
    {
        dmrAmbeSoftFrame fr;
        dmrVoice_softFrame(bits, nullptr, fr);
        char d[49];
        unsigned u0 = 0;
        for (int i = 0; i < 12; i++) {
            d[i] = (char)fr[0][23 - i].bit;
            u0 = (u0 << 1) | fr[0][23 - i].bit;
        }
        unsigned pr = 16 * u0;
        for (int i = 0; i < 12; i++) {
            pr = (173 * pr + 13849) % 65536;
            d[12 + i] = (char)(fr[1][22 - i].bit ^ (pr / 32768));
        }
        for (int i = 0; i < 11; i++)
            d[24 + i] = (char)fr[2][10 - i].bit;
        for (int i = 0; i < 14; i++)
            d[35 + i] = (char)fr[3][13 - i].bit;
        nxdnCrypt_frame(key, pos, d);
        return std::string(d, d + 49);
    }
};

struct Call {
    uint32_t called = 0x1B91FD; /* 1234567 */
    uint32_t own = 0x68BF08;    /* 468956* */
    uint8_t code = 12;
    uint8_t version = DPMR_V_STANDARD;
    uint8_t mode = DPMR_M_VOICE;
    uint16_t key = 0; /* Scrambles, with version 3 */
};

void addPreamble(Bits &b, unsigned bits = 72)
{
    for (unsigned i = 0; i < bits; i += 8)
        appendWord(b, 0x5F, 8);
}

void addHeader(Bits &b, const Call &c, uint8_t type = DPMR_HT_CALL,
               uint64_t sync = DPMR_FS1)
{
    struct dpmrHeader h = {};
    uint8_t hi[DPMR_HI_BITS], cc[24];
    h.type = type;
    h.called = c.called;
    h.own = c.own;
    h.mode = c.mode;
    h.version = c.version;
    h.format = 1;
    dpmr_headerEncode(&h, hi);
    dpmr_putChannelCode(c.code, cc);
    appendWord(b, sync, 48);
    append(b, hi, sizeof(hi));
    append(b, cc, sizeof(cc));
    append(b, hi, sizeof(hi));
}

void addFrame(Bits &b, const Call &c, Speech &sp, unsigned fn,
              uint32_t slow = 0)
{
    static const unsigned shift[4] = { 12, 0, 12, 0 };
    struct dpmrCch cch = {};
    uint8_t bits[DPMR_CCH_BITS], cc[24];
    cch.fn = (uint8_t)fn;
    cch.id = (uint16_t)(((fn < 2 ? c.called : c.own) >> shift[fn]) & 0xFFF);
    cch.mode = c.mode;
    cch.version = c.version;
    cch.format = 1;
    cch.slow = slow;
    dpmr_cchEncode(&cch, bits);
    if (fn & 1) {
        dpmr_putChannelCode(c.code, cc);
        append(b, cc, sizeof(cc));
    } else {
        appendWord(b, DPMR_FS2, 24);
    }
    append(b, bits, sizeof(bits));
    for (unsigned i = 0; i < 4; i++) {
        Bits v = sp.frame(c.key, 4 * fn + i);
        append(b, v.data(), v.size());
    }
}

void addEnd(Bits &b)
{
    struct dpmrEnd e = {};
    uint8_t bits[DPMR_END_BITS];
    dpmr_endEncode(&e, bits);
    appendWord(b, DPMR_FS3, 24);
    append(b, bits, sizeof(bits));
}

/* A call: header, superframes, end frame */
Bits callBits(const Call &c, Speech &sp, int superframes)
{
    Bits b;
    addPreamble(b);
    addHeader(b, c);
    for (int s = 0; s < superframes; s++)
        for (unsigned fn = 0; fn < 4; fn++)
            addFrame(b, c, sp, fn);
    addEnd(b);
    return b;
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

/* A transmitter's pulse (490 12.2, as NXDN's): the root raised cosine times
 * the sinc of a held symbol, tabled every 1/480 symbol over +-5.5 */
double txPulse(double t)
{
    static const int res = 480, half = 11 * res / 2;
    static std::vector<double> table;
    if (table.empty()) {
        table.resize(2 * half + 2);
        for (int i = 0; i <= 2 * half + 1; i++) {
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

struct Channel {
    int lead = 4800;      /* Samples before it */
    double ppm = 0;       /* Symbol clock */
    double outer = 3400;  /* Outer level */
    double dc = 0;        /* Offset (a carrier error) */
    double wander = 0;    /* DC wandering by this, at 3 Hz */
    double noise = 0;     /* Sigma a sample */
    bool invert = false;
    unsigned seed = 3;
};

/* Discriminator output at 48 kHz */
std::vector<int16_t> modulate(const Bits &bits, const Channel &ch)
{
    std::vector<double> sym;
    for (size_t i = 0; i + 1 < bits.size(); i += 2) {
        double v = bits[i + 1] ? 3.0 : 1.0;
        sym.push_back(bits[i] ? -v : v);
    }
    std::mt19937 rng(ch.seed);
    std::normal_distribution<double> gauss(0.0, 1.0);
    double rate = 2400.0 * (1.0 + ch.ppm * 1e-6) / 48000.0;
    size_t total = (size_t)ch.lead + (size_t)((double)sym.size() / rate)
                 + 14400;
    std::vector<int16_t> out(total);
    for (size_t n = 0; n < total; n++) {
        double v = 0;
        if ((long)n >= ch.lead) {
            double t = (double)((long)n - ch.lead) * rate;
            long k0 = (long)std::floor(t);
            for (long k = k0 - 5; k <= k0 + 5; k++)
                if (k >= 0 && k < (long)sym.size())
                    v += sym[(size_t)k] * txPulse(t - (double)k);
        }
        v = v * ch.outer / 3.0 * (ch.invert ? -1 : 1) + ch.dc
          + ch.wander * std::sin(2 * M_PI * 3.0 * (double)n / 48000.0)
          + ch.noise * gauss(rng);
        out[n] = (int16_t)std::max(-32768.0, std::min(32767.0, v));
    }
    return out;
}

struct Rx {
    struct dpmrLink link;
    std::vector<dpmrEvent> events;
    std::vector<Bits> voice; /* Frames of 72 bits */
    std::vector<uint8_t> pos;
    bool scrambled = false;

    Rx()
    {
        dpmrLink_init(
            &link,
            [](void *u, const dpmrEvent *ev) {
                Rx *rx = static_cast<Rx *>(u);
                rx->events.push_back(*ev);
                if (ev->type != DPMR_EV_VOICE)
                    return;
                rx->scrambled = ev->u.voice.scrambled;
                for (unsigned i = 0; i < DPMR_TCH_FRAMES; i++) {
                    const uint8_t *b = ev->u.voice.bits + i * DPMR_TCH_BITS;
                    rx->voice.emplace_back(b, b + DPMR_TCH_BITS);
                    rx->pos.push_back((uint8_t)(ev->u.voice.pos + i));
                }
            },
            this);
    }

    void run(const std::vector<int16_t> &s)
    {
        for (size_t i = 0; i < s.size(); i += 1440)
            dpmrLink_process(&link, &s[i],
                             (unsigned)std::min<size_t>(1440, s.size() - i));
    }

    int count(enum dpmrCallWhat what) const
    {
        int n = 0;
        for (const auto &e : events)
            n += (e.type == DPMR_EV_CALL && e.u.call.what == what);
        return n;
    }

    int headers() const
    {
        int n = 0;
        for (const auto &e : events)
            n += (e.type == DPMR_EV_HEADER);
        return n;
    }

    const dpmrEvent &last(enum dpmrCallWhat what) const
    {
        for (auto e = events.rbegin(); e != events.rend(); ++e)
            if (e->type == DPMR_EV_CALL && e->u.call.what == what)
                return *e;
        FAIL("no such call event");
        return events.front();
    }

    /* Voice frames that are those sent, from the first'th on */
    size_t right(const Speech &sp, uint16_t key, size_t first = 0) const
    {
        size_t n = 0;
        for (size_t i = 0; i < voice.size() && first + i < sp.sent.size(); i++)
            n += Speech::read(voice[i].data(), key, pos[i])
              == sp.sent[first + i];
        return n;
    }
};

std::string idText(uint32_t id)
{
    char t[DPMR_ID_TEXT];
    dpmr_idText(id, t);
    return t;
}

/* What is heard of a scrambled call with a key entered: voice frames let
 * through, and the last state */
unsigned heardWith(const Rx &rx, uint16_t key, enum dpmrKeyState *state,
                   struct dpmrVoice *v)
{
    unsigned n = 0;
    for (size_t i = 0; i + 3 < rx.voice.size(); i += 4) {
        Bits four;
        for (size_t k = 0; k < 4; k++)
            append(four, rx.voice[i + k].data(), 72);
        *state = dpmrVoice_scrambled(v, four.data(), key, rx.pos[i]);
        n += (*state == DPMR_KEY_OK) ? 4 : 0;
    }
    return n;
}

} // namespace

TEST_CASE("dPMR Hamming code, CRCs and whitening", "[dpmr][coding]")
{
    /* The parity of each data bit, first bit first (490 table 7.1) */
    static const uint8_t parity[8] = { 0xE, 0x7, 0xA, 0x5, 0xB, 0xC, 0x6, 0x3 };
    for (unsigned i = 0; i < 8; i++)
        REQUIRE(dpmr_hammingEncode((uint8_t)(0x80 >> i))
                == ((0x80 >> i) << 4 | parity[i]));

    /* x^9 + x^5 + 1 from all ones, the first 72 bits */
    Bits zero(72, 0);
    dpmr_whiten(zero.data(), 72);
    REQUIRE(zero == hexBits("FF83DF1732094ED1E7"));

    /* A remainder of its own codeword is zero */
    std::mt19937 rng(5);
    for (int t = 0; t < 20; t++) {
        Bits b(48);
        for (auto &x : b)
            x = (uint8_t)(rng() & 1);
        dpmr_putBits(dpmr_crc7(b.data(), 41), 7, &b[41]);
        REQUIRE(dpmr_crc7(b.data(), 48) == 0);
        dpmr_putBits(dpmr_crc8(b.data(), 40), 8, &b[40]);
        REQUIRE(dpmr_crc8(b.data(), 48) == 0);
    }
}

/*
 * Control channels as sent, made by another encoder: dsd-neo's reference
 * vectors (tests/protocol/dpmr/fixtures at 0aad2bc, GPL-3.0-or-later), a call
 * from 7654321 to 1234567 on code 12
 */
TEST_CASE("dPMR control channel against dsd-neo's vectors", "[dpmr][coding]")
{
    static const struct {
        const char *air;
        uint8_t fn;
        uint16_t id;
        uint64_t info; /* 41 bits and the CRC */
    } ref[] = {
        { "8AE7983C3A0E971C3B", 0, 0x1B9, 0x06E488D159B1 },
        { "98F64F383BE99C4CEB", 1, 0x1FD, 0x47F488626ACA },
        { "0BEE09FA3B87CB6602", 2, 0xAAF, 0xAABC89F37BA8 },
        { "10DFBE746A40D16222", 3, 0xDBB, 0xF6EC894480F7 },
    };
    for (const auto &r : ref) {
        Bits air = hexBits(r.air);
        struct dpmrCch c;
        REQUIRE(dpmr_cchDecode(air.data(), nullptr, &c));
        REQUIRE(c.fn == r.fn);
        REQUIRE(c.id == r.id);
        REQUIRE(c.mode == DPMR_M_VOICE_SLOW);
        REQUIRE(c.version == 0);
        REQUIRE(c.format == 1);
        REQUIRE(c.slow == ((r.info >> 7) & 0x3FFFF));
        uint8_t back[DPMR_CCH_BITS];
        dpmr_cchEncode(&c, back);
        REQUIRE(Bits(back, back + sizeof(back)) == air);

        /* An error in each Hamming word is corrected: six bits in a row,
         * as they are interleaved */
        for (unsigned i = 0; i < DPMR_CCH_BITS; i += 6) {
            Bits bad = air;
            for (unsigned k = 0; k < 6; k++)
                bad[i + k] ^= 1;
            struct dpmrCch d;
            REQUIRE(dpmr_cchDecode(bad.data(), nullptr, &d));
            REQUIRE(d.id == c.id);
        }
    }
    REQUIRE(idText(0x1B91FD) == "1234567");
    REQUIRE(idText(0xAAFDBB) == "7654321");
}

TEST_CASE("dPMR header and end frame", "[dpmr][coding]")
{
    struct dpmrHeader h = {}, g;
    h.type = DPMR_HT_ACK;
    h.called = 0x123456;
    h.own = 0xABCDEF;
    h.mode = 5;
    h.version = 3;
    h.format = 2;
    h.reserved = 1;
    h.ciType = 7;
    h.ci = 0x0A;
    uint8_t hi[DPMR_HI_BITS];
    dpmr_headerEncode(&h, hi);
    for (unsigned k = 0; k < 10; k++)
        hi[50 + k] ^= 1; /* One in each word */
    REQUIRE(dpmr_headerDecode(hi, nullptr, &g));
    REQUIRE(g.type == h.type);
    REQUIRE(g.called == h.called);
    REQUIRE(g.own == h.own);
    REQUIRE(g.mode == h.mode);
    REQUIRE(g.version == h.version);
    REQUIRE(g.format == h.format);
    REQUIRE(g.reserved == h.reserved);
    REQUIRE(g.ciType == h.ciType);
    REQUIRE(g.ci == h.ci);

    struct dpmrEnd e = { 1, 1, 4, 21, 0 }, f;
    uint8_t bits[DPMR_END_BITS];
    dpmr_endEncode(&e, bits);
    REQUIRE(dpmr_endDecode(bits, nullptr, &f));
    REQUIRE(f.status == 21);
    /* The first copy lost: the second, whitened from the start again (490
     * 9.6, 658 11.6), so the same bits ... */
    uint8_t cut[DPMR_END_BITS];
    memcpy(cut, bits, sizeof(cut));
    REQUIRE(memcmp(bits, &bits[36], 36) == 0);
    for (unsigned i = 0; i < 36; i += 2)
        cut[i] ^= 1;
    memset(&f, 0, sizeof(f));
    REQUIRE(dpmr_endDecode(cut, nullptr, &f));
    REQUIRE(f.status == 21);
    REQUIRE(f.wait == 4);
    /* ... or on from the first (one of the recordings) */
    dpmr_whiten(&cut[36], 36);
    uint8_t run[DPMR_END_BITS] = { 0 };
    dpmr_whiten(run, sizeof(run));
    for (unsigned i = 36; i < 72; i++)
        cut[i] ^= run[i];
    memset(&f, 0, sizeof(f));
    REQUIRE(dpmr_endDecode(cut, nullptr, &f));
    REQUIRE(f.status == 21);
}

TEST_CASE("dPMR channel codes", "[dpmr][coding]")
{
    /* 658 table 6.1, one of each row, and 490's A 1 and B 48 */
    static const struct {
        uint8_t code;
        uint32_t bits;
    } table[] = { { 0, 0x575F77 },  { 1, 0x577577 },  { 11, 0x5FFD5D },
                  { 20, 0x7555DD }, { 31, 0x7DF7F7 }, { 38, 0xD5DFFF },
                  { 47, 0xDDFFD7 }, { 48, 0xF75757 }, { 63, 0xFDFD77 } };
    uint8_t b[24];
    for (const auto &t : table) {
        dpmr_putChannelCode(t.code, b);
        REQUIRE(word(b, 24) == t.bits);
    }
    for (int c = 0; c < DPMR_CODES; c++) {
        dpmr_putChannelCode((uint8_t)c, b);
        REQUIRE(dpmr_channelCode(b) == c);
        for (unsigned i = 0; i < 24; i++) {
            b[i] ^= 1;
            REQUIRE(dpmr_channelCode(b) == c);
            b[i] ^= 1;
        }
    }
    /* FS2 is not one */
    dpmr_putBits(DPMR_FS2, 24, b);
    REQUIRE(dpmr_channelCode(b) == -1);
}

TEST_CASE("dPMR IDs as the standard has them", "[dpmr][coding]")
{
    /* 490 tables A.2, A.3 and A.4 */
    REQUIRE(idText(0x1B91FD) == "1234567");
    REQUIRE(idText(0x68BF08) == "468956*");
    REQUIRE(idText(0x02C00A) == "012345*");
    REQUIRE(idText(0x02C00B) == "0123460");
    REQUIRE(idText(0xDF6767) == "999****");
    REQUIRE(idText(0xF8339C) == "0******");
    REQUIRE(idText(0xF833A5) == "9******");
    REQUIRE(idText(0xF833A6) == "*******");
    REQUIRE(idText(0xDF6768) == "#DF6768");
    REQUIRE(idText(0xFFFFFF) == "#FFFFFF");
    REQUIRE(idText(1) == "0000001");
    REQUIRE(dpmr_idIsGroup(0x68BF08));
    REQUIRE(dpmr_idIsGroup(0xF833A6));
    REQUIRE_FALSE(dpmr_idIsGroup(0x1B91FD));
    REQUIRE_FALSE(dpmr_idIsGroup(0xFFFFFF));
}

TEST_CASE("dPMR call, clear, on all kinds of discriminator", "[dpmr][rx]")
{
    static const Channel channels[] = {
        {},
        { 4801, 20, 3400, 0, 0, 0, true, 3 },     /* Inverted */
        { 4805, -20, 3400, 2000, 0, 0, false, 3 }, /* 625 Hz off */
        { 4807, 2, 3400, -2000, 0, 0, true, 3 },
        { 4813, 0, 3400, 0, 700, 300, false, 3 },  /* DC wandering */
        { 4800, 2, 700, 100, 0, 60, false, 3 },    /* Low */
        { 4800, -2, 3400, 0, 0, 1500, true, 4 },   /* Noise */
    };
    for (const auto &ch : channels) {
        INFO("ppm " << ch.ppm << " dc " << ch.dc << " wander " << ch.wander
                    << " noise " << ch.noise << " inverted " << ch.invert);
        Call c;
        Speech sp(7);
        Rx rx;
        rx.run(modulate(callBits(c, sp, 5), ch));
        REQUIRE(rx.headers() == 1);
        REQUIRE(rx.count(DPMR_CALL_START) == 1);
        REQUIRE(rx.count(DPMR_CALL_END) == 1);
        /* The header names it at its start */
        const struct dpmrCall &s = rx.last(DPMR_CALL_START).u.call.call;
        REQUIRE(s.calledKnown);
        REQUIRE(s.ownKnown);
        REQUIRE_FALSE(s.late);
        const dpmrEvent &end = rx.last(DPMR_CALL_END);
        REQUIRE(end.u.call.endHeard);
        const struct dpmrCall &d = end.u.call.call;
        REQUIRE(d.called == c.called);
        REQUIRE(d.own == c.own);
        REQUIRE(d.codeKnown);
        REQUIRE(d.code == c.code);
        REQUIRE_FALSE(d.scrambled);
        REQUIRE_FALSE(d.otherVocoder);
        REQUIRE(rx.link.demod.inverted == ch.invert);
        /* All of the speech, nothing else */
        REQUIRE(rx.voice.size() == 80);
        REQUIRE_FALSE(rx.scrambled);
        for (size_t i = 0; i < rx.pos.size(); i++)
            REQUIRE(rx.pos[i] == i % 16);
        if (ch.noise < 1000)
            REQUIRE(rx.right(sp, 0) == 80);
        REQUIRE_FALSE(rx.link.active);
        REQUIRE_FALSE(rx.link.locked);
    }
}

TEST_CASE("dPMR calls joined late, on any frame", "[dpmr][rx]")
{
    for (unsigned cut = 0; cut < 8; cut++) {
        INFO("joined " << cut << " half frames in");
        Call c;
        Speech sp(9);
        Bits b = callBits(c, sp, 4);
        /* From the superframes' start on */
        b.erase(b.begin(), b.begin() + 72 + DPMR_HEADER_BITS + 192 * cut);
        Rx rx;
        rx.run(modulate(b, {}));
        REQUIRE(rx.count(DPMR_CALL_START) == 1);
        REQUIRE(rx.last(DPMR_CALL_START).u.call.call.late);
        const struct dpmrCall &d = rx.last(DPMR_CALL_END).u.call.call;
        REQUIRE(rx.last(DPMR_CALL_END).u.call.endHeard);
        REQUIRE(d.calledKnown);
        REQUIRE(d.ownKnown);
        REQUIRE(d.called == c.called);
        REQUIRE(d.own == c.own);
        REQUIRE(d.code == c.code);
        /* From the first FS2 in it, every other frame */
        size_t first = 8 * ((cut + 3) / 4);
        REQUIRE(rx.voice.size() == 64 - first);
        REQUIRE(rx.right(sp, 0, first) == 64 - first);
        REQUIRE(rx.pos[0] == first % 16);
    }
}

TEST_CASE("dPMR call that fades out, and the next one", "[dpmr][rx]")
{
    Call c;
    Speech sp(11);
    Bits b = callBits(c, sp, 3);
    b.resize(72 + DPMR_HEADER_BITS + 10 * DPMR_FRAME_BITS); /* No end */
    Channel ch;
    ch.noise = 300;
    std::vector<int16_t> s = modulate(b, ch);
    Call c2;
    c2.own = 0x02C00B;
    Speech sp2(12);
    std::vector<int16_t> t = modulate(callBits(c2, sp2, 2), ch);
    /* Half a second of noise between them */
    std::mt19937 rng(4);
    std::normal_distribution<double> gauss(0.0, 5000.0);
    for (int i = 0; i < 24000; i++)
        s.push_back((int16_t)std::max(-32000.0, std::min(32000.0, gauss(rng))));
    s.insert(s.end(), t.begin(), t.end());

    Rx rx;
    rx.run(s);
    REQUIRE(rx.count(DPMR_CALL_START) == 2);
    REQUIRE(rx.count(DPMR_CALL_END) == 2);
    int heard = 0;
    for (const auto &e : rx.events)
        heard += (e.type == DPMR_EV_CALL && e.u.call.what == DPMR_CALL_END
                  && e.u.call.endHeard);
    REQUIRE(heard == 1);
    /* No noise played as speech at the end of the first */
    REQUIRE(rx.voice.size() == 40 + 32);
    REQUIRE(rx.last(DPMR_CALL_END).u.call.call.own == c2.own);
}

TEST_CASE("dPMR call without an end, straight into another", "[dpmr][rx]")
{
    Call a, z;
    z.own = 0x02C00B;
    Speech sp(13);
    Bits b;
    for (unsigned fn = 0; fn < 8; fn++)
        addFrame(b, a, sp, fn % 4);
    for (unsigned fn = 0; fn < 8; fn++)
        addFrame(b, z, sp, fn % 4);
    addEnd(b);
    Rx rx;
    rx.run(modulate(b, {}));
    REQUIRE(rx.count(DPMR_CALL_START) == 2);
    REQUIRE(rx.count(DPMR_CALL_END) == 2);
    const struct dpmrCall &d = rx.last(DPMR_CALL_END).u.call.call;
    REQUIRE(d.own == z.own);
    REQUIRE(d.calledKnown);
    REQUIRE(d.called == z.called);
    REQUIRE(rx.voice.size() == 64);
}

TEST_CASE("dPMR headers that open no call", "[dpmr][rx]")
{
    /* Mode 2's channel maintenance between overs, a packet data header
     * (FS1 inverted), and a header with nothing after it */
    Call c;
    Bits b;
    addPreamble(b);
    addHeader(b, c, DPMR_HT_SYSTEM);
    addPreamble(b);
    addHeader(b, c, DPMR_HT_CALL, DPMR_FS1 ^ 0xAAAAAAAAAAAAull);
    addPreamble(b);
    addHeader(b, c);
    addEnd(b);
    Rx rx;
    rx.run(modulate(b, {}));
    REQUIRE(rx.count(DPMR_CALL_START) == 0);
    REQUIRE(rx.voice.empty());
    REQUIRE(rx.headers() == 2);
}

TEST_CASE("dPMR scrambled call: right key, none, another", "[dpmr][crypt]")
{
    const uint16_t KEY = 12013;
    Call c;
    c.version = DPMR_V_MAKER;
    c.key = KEY;
    Speech sp(17);
    Rx rx;
    rx.run(modulate(callBits(c, sp, 20), {}));
    REQUIRE(rx.count(DPMR_CALL_START) == 1);
    REQUIRE(rx.last(DPMR_CALL_START).u.call.call.scrambled);
    REQUIRE(rx.scrambled);
    REQUIRE(rx.voice.size() == 320);
    /* The scrambler comes before the vocoder's code: still AMBE+2 */
    REQUIRE_FALSE(rx.last(DPMR_CALL_END).u.call.call.otherVocoder);

    REQUIRE(rx.right(sp, KEY) == 320);
    REQUIRE(rx.right(sp, 0) == 0);

    enum dpmrKeyState state;
    struct dpmrVoice v;
    dpmrVoice_init(&v);
    REQUIRE(heardWith(rx, KEY, &state, &v) == 320);
    REQUIRE(state == DPMR_KEY_OK);

    /* No key: never played */
    dpmrVoice_init(&v);
    REQUIRE(heardWith(rx, 0, &state, &v) == 0);
    REQUIRE(state == DPMR_KEY_NONE);

    /* Another key: muted within a second, and still at the next call */
    for (uint16_t other : { 1, 12012, 20000, 32767 }) {
        INFO("key " << other);
        dpmrVoice_init(&v);
        REQUIRE(heardWith(rx, other, &state, &v) <= 48);
        REQUIRE(state == DPMR_KEY_WRONG);
        REQUIRE(heardWith(rx, other, &state, &v) == 0);
        /* The right one entered: heard at once */
        REQUIRE(heardWith(rx, KEY, &state, &v) == 320);
    }

    /* Joined late, the keystream's place comes from the frame number */
    Speech sp2(18);
    Bits b = callBits(c, sp2, 3);
    b.erase(b.begin(), b.begin() + 72 + DPMR_HEADER_BITS + 500);
    Rx late;
    late.run(modulate(b, {}));
    REQUIRE(late.voice.size() == 40);
    REQUIRE(late.right(sp2, KEY, 8) == 40);
}

TEST_CASE("dPMR speech of another vocoder is muted", "[dpmr][rx]")
{
    Call c;
    Speech sp(19);
    Bits b = callBits(c, sp, 10);
    std::mt19937 rng(20);
    for (size_t f = 0; f < 40; f++)
        for (size_t i = DPMR_TCH_AT; i < DPMR_FRAME_BITS; i++)
            b[72 + DPMR_HEADER_BITS + f * DPMR_FRAME_BITS + i] =
                (uint8_t)(rng() & 1);
    Rx rx;
    rx.run(modulate(b, {}));
    REQUIRE(rx.count(DPMR_CALL_START) == 1);
    REQUIRE(rx.last(DPMR_CALL_END).u.call.call.otherVocoder);
    REQUIRE(rx.last(DPMR_CALL_END).u.call.call.own == c.own);
    REQUIRE(rx.voice.size() <= 16);
}

TEST_CASE("dPMR data after the speech is not played", "[dpmr][rx]")
{
    Call c;
    c.mode = DPMR_M_VOICE_DATA;
    Speech sp(21);
    Bits b;
    addPreamble(b);
    addHeader(b, c);
    for (unsigned fn = 0; fn < 4; fn++)
        addFrame(b, c, sp, fn);
    /* DP 11 (490 table 5.9a): five bits, then it */
    for (unsigned fn = 0; fn < 4; fn++)
        addFrame(b, c, sp, fn, 3u << 11);
    addEnd(b);
    Rx rx;
    rx.run(modulate(b, {}));
    REQUIRE(rx.voice.size() == 16);
    REQUIRE(rx.last(DPMR_CALL_END).u.call.endHeard);
}

TEST_CASE("dPMR: noise makes no call", "[dpmr][rx]")
{
    /* Ten minutes of it, white and as a discriminator's band limited */
    std::mt19937 rng(31);
    std::normal_distribution<float> gauss(0.0f, 1.0f);
    for (bool low : { false, true }) {
        Rx rx;
        float y = 0;
        std::vector<int16_t> s(1440);
        for (int n = 0; n < 10000; n++) {
            for (auto &x : s) {
                float w = gauss(rng);
                y = low ? 0.75f * y + 0.25f * w : w;
                x = (int16_t)std::max(-32000.0f,
                                      std::min(32000.0f, 9000.0f * y));
            }
            rx.run(s);
        }
        REQUIRE(rx.count(DPMR_CALL_START) == 0);
        REQUIRE(rx.voice.empty());
        REQUIRE(rx.headers() == 0);
    }
}

TEST_CASE("NXDN48 makes no dPMR call, nor dPMR an NXDN one", "[dpmr][nxdn]")
{
    /* An NXDN48 call's frames: FSW, LICH, SACCH, random speech */
    std::mt19937 rng(41);
    Bits b;
    uint8_t vcall[10] = { NXDN_MSG_VCALL, 0, 0x20, 0, 5, 0, 100, 0, 0, 0 };
    for (int i = 0; i < 100; i++) {
        uint8_t f[384] = { 0 }, sacch[4] = { 1, 0, 0, 0 };
        bool header = i < 2;
        nxdn_putFsw(f);
        nxdn_putLich(f, (uint8_t)((NXDN_RFCT_RDCH << 6)
                                  | ((header ? NXDN_FCT_SACCH_NS :
                                               NXDN_FCT_SACCH_SS)
                                     << 4)
                                  | ((header ? NXDN_STEAL_FACCH :
                                               NXDN_STEAL_NONE)
                                     << 2)));
        if (!header)
            sacch[0] = (uint8_t)(((3 - (i - 2) % 4) << 6) | 1);
        nxdn_putSacch(f, sacch);
        if (header) {
            nxdn_putFacch1(f, NXDN_PAYLOAD_AT, vcall);
            nxdn_putFacch1(f, NXDN_PAYLOAD_AT + NXDN_FACCH1_BITS, vcall);
        } else {
            for (unsigned k = NXDN_PAYLOAD_AT; k < 384; k++)
                f[k] = (uint8_t)(rng() & 1);
        }
        nxdn_scramble(f);
        append(b, f, 384);
    }
    struct Count {
        int calls = 0;
    } n;
    static struct nxdnLink link;
    nxdnLink_init(
        &link,
        [](void *u, const nxdnEvent *ev) {
            if (ev->type == NXDN_EV_CALL)
                static_cast<Count *>(u)->calls++;
        },
        &n);
    std::vector<int16_t> s = modulate(b, {});
    nxdnLink_process(&link, s.data(), (unsigned)s.size());
    REQUIRE(n.calls > 0); /* It is an NXDN call */
    Rx rx;
    rx.run(s);
    REQUIRE(rx.count(DPMR_CALL_START) == 0);
    REQUIRE(rx.voice.empty());

    /* And the other way round, both polarities */
    for (bool invert : { false, true }) {
        n.calls = 0;
        nxdnLink_init(&link, link.onEvent, &n);
        Channel ch;
        ch.invert = invert;
        Speech sp(42);
        s = modulate(callBits(Call(), sp, 25), ch);
        nxdnLink_process(&link, s.data(), (unsigned)s.size());
        REQUIRE(n.calls == 0);
    }
}

TEST_CASE("dPMR status: channel code filter, red, last heard", "[dpmr][status]")
{
    static struct dpmrStatus s;
    struct dpmrEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = DPMR_EV_CALL;
    ev.u.call.what = DPMR_CALL_START;
    ev.u.call.call.ownKnown = true;
    ev.u.call.call.own = 0x1B91FD;
    ev.u.call.call.codeKnown = true;
    ev.u.call.call.code = 12;
    struct dpmrEvent voice;
    memset(&voice, 0, sizeof(voice));
    voice.type = DPMR_EV_VOICE;

    dpmrStatus_reset(446100000);
    dpmrStatus_setCode(0);
    REQUIRE(dpmrStatus_onEvent(&ev, 1000));
    REQUIRE(dpmrStatus_onEvent(&voice, 1100));
    dpmr_getStatus(&s);
    REQUIRE(dpmr_shownCall(&s, 1100) == &s.current);
    ev.u.call.what = DPMR_CALL_END;
    REQUIRE(dpmrStatus_onEvent(&ev, 2000));
    dpmr_getStatus(&s);
    REQUIRE(dpmr_shownCall(&s, 2100) == &s.recent[0]);
    REQUIRE(dpmr_shownCall(&s, 2000 + DPMR_STATUS_HANG_MS) == nullptr);

    /* On another code: hidden and silent, and once it is not known */
    ev.u.call.what = DPMR_CALL_START;
    dpmrStatus_setCode(12); /* Code 11 */
    REQUIRE_FALSE(dpmrStatus_onEvent(&ev, 3000));
    REQUIRE_FALSE(dpmrStatus_onEvent(&voice, 3100));
    ev.u.call.what = DPMR_CALL_END;
    REQUIRE_FALSE(dpmrStatus_onEvent(&ev, 3200));
    dpmrStatus_setCode(13);
    ev.u.call.what = DPMR_CALL_START;
    ev.u.call.call.codeKnown = false;
    REQUIRE_FALSE(dpmrStatus_onEvent(&ev, 4000));
    ev.u.call.what = DPMR_CALL_UPDATE;
    ev.u.call.call.codeKnown = true;
    REQUIRE(dpmrStatus_onEvent(&ev, 4100));
    REQUIRE(dpmrStatus_onEvent(&voice, 4200));

    /* Red: silent until it ends */
    REQUIRE(dpmrStatus_stopCall(4300));
    REQUIRE_FALSE(dpmrStatus_onEvent(&voice, 4400));
    REQUIRE_FALSE(dpmrStatus_onEvent(&ev, 4500));
    dpmr_getStatus(&s);
    REQUIRE(dpmr_shownCall(&s, 4500) == nullptr);
    REQUIRE(s.nRecent == 1); /* The same caller, once */
    ev.u.call.what = DPMR_CALL_END;
    REQUIRE_FALSE(dpmrStatus_onEvent(&ev, 4600));
    ev.u.call.what = DPMR_CALL_START;
    REQUIRE(dpmrStatus_onEvent(&ev, 5000));

    /* What is said about a call without speech */
    struct dpmrStatusCall c;
    memset(&c, 0, sizeof(c));
    REQUIRE(dpmr_silentText(&c) == nullptr);
    c.call.scrambled = true;
    REQUIRE(std::string(dpmr_silentText(&c)) == "Scrambled");
    c.key = DPMR_KEY_WRONG;
    REQUIRE(std::string(dpmr_silentText(&c)) == "Wrong key");
    c.key = DPMR_KEY_OK;
    REQUIRE(dpmr_silentText(&c) == nullptr);
    dpmrStatus_setCode(0);
    dpmrStatus_reset(0);
}
