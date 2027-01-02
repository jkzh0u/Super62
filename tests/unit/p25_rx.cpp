/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <random>
#include <vector>
#include "protocols/P25/P25Coding.h"
#include "protocols/P25/P25Demod.h"
#include "protocols/P25/P25Link.h"
#include "protocols/P25/P25P2.h"
#include "protocols/P25/P25Status.h"
#include "protocols/P25/P25Trunk.h"
#include "protocols/P25/P25Tx.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace
{

/* ------------------------------------------------------------------------
 * C4FM transmitter, 48 kHz: raised cosine (alpha 0.2) and the 1/sinc
 * shaping filter (TIA-102.BAAA), made by sampling their response
 */
const int TX_SPS = 10;
const int TX_HALF = 8 * TX_SPS; /* +-8 symbols */

std::vector<double> c4fmTaps()
{
    std::vector<double> h(2 * TX_HALF + 1);
    const double a = 0.2, rs = 4800.0, fs = 48000.0;
    for (int n = -TX_HALF; n <= TX_HALF; n++) {
        double t = n / fs, v = 0;
        for (double f = 0.5; f < 2880.0; f += 1.0) {
            double rc;
            double f1 = (1 - a) * rs / 2;
            if (f <= f1)
                rc = 1;
            else
                rc = 0.5 * (1 + cos(M_PI * (f - f1) / (a * rs)));
            double x = M_PI * f / rs;
            double p = x / sin(x);
            v += 2 * rc * p * cos(2 * M_PI * f * t);
        }
        h[n + TX_HALF] = v;
    }
    /* A symbol of 1 peaks at 1 */
    double peak = 0;
    for (int k = -TX_HALF; k <= TX_HALF; k += TX_SPS)
        peak += (k == 0) ? h[TX_HALF] : 0;
    for (auto &x : h)
        x /= peak;
    return h;
}

struct Channel {
    double level = 2500; /* Outer symbol (+3) in samples */
    double dc = 0;
    double noise = 0;    /* RMS */
    bool invert = false;
    unsigned seed = 1;
};

/** Symbols (dibits) into 48 kHz samples */
std::vector<int16_t> modulate(const std::vector<uint8_t> &dibits,
                              const Channel &ch)
{
    static const std::vector<double> h = c4fmTaps();
    static const double lv[4] = { 1, 3, -1, -3 };
    size_t n = dibits.size() * TX_SPS + 2 * TX_HALF + 200;
    std::vector<double> y(n, 0.0);
    for (size_t k = 0; k < dibits.size(); k++) {
        double a = lv[dibits[k] & 3] / 3.0 * ch.level;
        size_t c = 100 + k * TX_SPS + TX_HALF;
        for (int i = -TX_HALF; i <= TX_HALF; i++)
            y[c + i] += a * h[i + TX_HALF];
    }
    std::mt19937 rng(ch.seed);
    std::normal_distribution<double> g(0, 1);
    std::vector<int16_t> out(n);
    for (size_t i = 0; i < n; i++) {
        double v = (ch.invert ? -y[i] : y[i]) + ch.dc + ch.noise * g(rng);
        out[i] = (int16_t)std::max(-32768.0, std::min(32767.0, v));
    }
    return out;
}

/* ------------------------------------------------------------------------
 * LSM (simulcast CQPSK) transmitter, then an FM discriminator, 48 kHz: each
 * symbol a phase step of 1/4 of pi per unit (+3 is 3/4 of pi), root raised
 * cosine (alpha 0.2) on I and Q
 */
std::vector<double> rrcTaps(int sps)
{
    const int half = 8 * sps;
    std::vector<double> h(2 * half + 1);
    const double a = 0.2;
    double e = 0;
    for (int n = -half; n <= half; n++) {
        double t = n / (double)sps, v;
        if (n == 0)
            v = 1 - a + 4 * a / M_PI;
        else if (std::fabs(std::fabs(4 * a * t) - 1) < 1e-9)
            v = a / std::sqrt(2.0)
              * ((1 + 2 / M_PI) * std::sin(M_PI / (4 * a))
                 + (1 - 2 / M_PI) * std::cos(M_PI / (4 * a)));
        else
            v = (std::sin(M_PI * t * (1 - a))
                 + 4 * a * t * std::cos(M_PI * t * (1 + a)))
              / (M_PI * t * (1 - (4 * a * t) * (4 * a * t)));
        h[n + half] = v;
        e += v * v;
    }
    for (auto &x : h)
        x /= std::sqrt(e / sps);
    return h;
}

/** Symbols (dibits) into the discriminator's 48 kHz samples: ch.level is
 *  the output for the frequency of a +3 C4FM symbol (1800 Hz). sps 10 is
 *  Phase 1's 4800 symbols/s, 8 Phase 2's 6000 (H-DQPSK, the same steps) */
std::vector<int16_t> modulateLsm(const std::vector<uint8_t> &dibits,
                                 const Channel &ch, int sps = TX_SPS)
{
    const std::vector<double> h = rrcTaps(sps);
    const int half = 8 * sps;
    static const double lv[4] = { 1, 3, -1, -3 };
    size_t n = dibits.size() * sps + 2 * half + 200;
    std::vector<double> re(n, 0.0), im(n, 0.0);
    double ph = 0;
    for (size_t k = 0; k < dibits.size(); k++) {
        ph += lv[dibits[k] & 3] * M_PI / 4;
        double c = std::cos(ph), s = std::sin(ph);
        size_t at = 100 + k * sps + half;
        for (int i = -half; i <= half; i++) {
            re[at + i] += c * h[i + half];
            im[at + i] += s * h[i + half];
        }
    }
    std::mt19937 rng(ch.seed);
    std::normal_distribution<double> g(0, 1);
    std::vector<int16_t> out(n, 0);
    for (size_t i = 1; i < n; i++) {
        /* The phase step from the sample before, as a frequency */
        double r = re[i] * re[i - 1] + im[i] * im[i - 1];
        double q = im[i] * re[i - 1] - re[i] * im[i - 1];
        double hz = std::atan2(q, r) * 48000.0 / (2 * M_PI);
        double v = hz / 1800.0 * ch.level;
        v = (ch.invert ? -v : v) + ch.dc + ch.noise * g(rng);
        out[i] = (int16_t)std::max(-32768.0, std::min(32767.0, v));
    }
    return out;
}

/* ------------------------------------------------------------------------
 * Events seen
 */
struct Seen {
    std::vector<p25Event> events;
    std::vector<p25Call> calls;
    std::vector<std::vector<uint8_t>> voice;
    std::vector<bool> voiceEnc;
    std::vector<std::vector<uint8_t>> tsbks;
    std::vector<std::vector<uint8_t>> mbts;
    int locks = 0, unlocks = 0;
};

void onEvent(void *user, const p25Event *ev)
{
    Seen *s = (Seen *)user;
    s->events.push_back(*ev);
    switch (ev->type) {
        case P25_EV_LOCK:
            (ev->u.lock.locked ? s->locks : s->unlocks)++;
            break;
        case P25_EV_CALL:
            s->calls.push_back(ev->u.call.call);
            break;
        case P25_EV_VOICE:
            s->voice.emplace_back(ev->u.voice.bits,
                                  ev->u.voice.bits + P25_IMBE_BITS);
            s->voiceEnc.push_back(ev->u.voice.encrypted);
            break;
        case P25_EV_TSBK:
            s->tsbks.emplace_back(ev->u.tsbk.block,
                                  ev->u.tsbk.block + P25_TSBK_BYTES);
            break;
        case P25_EV_MBT:
            s->mbts.emplace_back(ev->u.mbt.header, ev->u.mbt.header + 12);
            break;
    }
}

int countCalls(const Seen &s, p25CallWhat what)
{
    int n = 0;
    for (auto &e : s.events)
        if (e.type == P25_EV_CALL && e.u.call.what == what)
            n++;
    return n;
}

const p25Call *lastCall(const Seen &s)
{
    return s.calls.empty() ? nullptr : &s.calls.back();
}

/** A call's frames: HDU, nSuper LDU1+LDU2, TDU; voice frames random */
struct CallSpec {
    uint16_t nac = 0x293;
    uint16_t tg = 1234;
    uint32_t src = 7654321;
    uint8_t opts = 0;
    bool header = true;
    bool encrypted = false;
    int supers = 2;
    bool tdulc = false;
};

std::vector<uint8_t> callFrames(const CallSpec &c,
                                std::vector<std::vector<uint8_t>> &voiceOut,
                                unsigned seed = 7)
{
    std::mt19937 rng(seed);
    std::vector<uint8_t> out;
    uint8_t buf[P25_LDU_SYMBOLS];
    p25TxCrypt crypt;
    memset(&crypt, 0, sizeof(crypt));
    crypt.algId = c.encrypted ? 0x84 : P25_ALG_CLEAR;
    crypt.keyId = c.encrypted ? 0x1234 : 0;
    if (c.header) {
        unsigned n = p25Tx_hdu(c.nac, c.tg, 0, &crypt, buf);
        out.insert(out.end(), buf, buf + n);
    }
    uint8_t lc[9];
    p25Tx_lcGroup(c.tg, c.src, (uint8_t)(c.opts | (c.encrypted ? 0x40 : 0)),
                  lc);
    for (int s = 0; s < c.supers; s++) {
        for (int half = 0; half < 2; half++) {
            uint8_t v[P25_LDU_VOICE][P25_IMBE_BITS];
            for (auto &f : v) {
                for (auto &b : f)
                    b = rng() & 1;
                voiceOut.emplace_back(f, f + P25_IMBE_BITS);
            }
            unsigned n = half ? p25Tx_ldu2(c.nac, &crypt, v, buf) :
                                p25Tx_ldu1(c.nac, lc, v, buf);
            out.insert(out.end(), buf, buf + n);
        }
    }
    unsigned n = c.tdulc ? p25Tx_tdulc(c.nac, lc, buf) : p25Tx_tdu(c.nac, buf);
    out.insert(out.end(), buf, buf + n);
    return out;
}

/** Symbols straight into the link layer, frame by frame */
void feedSymbols(p25Link &l, const std::vector<uint8_t> &dibits)
{
    size_t i = 0;
    while (i < dibits.size()) {
        p25SyncInfo si = { true, 1, 1, 0, false, 0 };
        p25Link_sync(&l, &si);
        size_t k = P25_SYNC_SYMBOLS;
        for (;;) {
            if (i + k >= dibits.size())
                return;
            p25SymAnswer a = p25Link_symbol(&l, (unsigned)k,
                                            p25_dibitSym(dibits[i + k]));
            k++;
            if (a == P25_SYM_END)
                break;
            REQUIRE(a != P25_SYM_LOST);
        }
        i += k;
    }
}

void feedSamples(p25Link &l, const std::vector<int16_t> &s, size_t chunk = 1440)
{
    for (size_t i = 0; i < s.size(); i += chunk)
        p25Link_process(&l, &s[i], (unsigned)std::min(chunk, s.size() - i));
}

int bitErrors(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b)
{
    int n = 0;
    for (size_t i = 0; i < a.size() && i < b.size(); i++)
        n += (a[i] != b[i]);
    return n;
}

} // namespace

/* ------------------------------------------------------------------------ */

TEST_CASE("P25 NID BCH corrects up to its limit", "[p25][coding]")
{
    std::mt19937 rng(3);
    const uint8_t duids[] = { P25_DUID_HDU,  P25_DUID_TDU,  P25_DUID_LDU1,
                              P25_DUID_TSDU, P25_DUID_LDU2, P25_DUID_PDU,
                              P25_DUID_TDULC };
    for (int trial = 0; trial < 2000; trial++) {
        uint16_t nac = rng() & 0xFFF;
        uint8_t duid = duids[rng() % 7];
        uint8_t bits[64];
        p25_encodeNid(nac, duid, bits);
        int nerr = trial % (P25_NID_MAX_ERRORS + 1);
        for (int e = 0; e < nerr;) {
            unsigned p = rng() % 63;
            if (bits[p] < 2) {
                bits[p] ^= 1;
                bits[p] |= 2; /* Marked: not twice */
                e++;
            }
        }
        for (auto &b : bits)
            b &= 1;
        uint16_t n2;
        uint8_t d2;
        REQUIRE(p25_decodeNid(bits, &n2, &d2) == nerr);
        REQUIRE(n2 == nac);
        REQUIRE(d2 == duid);
    }
}

TEST_CASE("P25 NID rejects noise", "[p25][coding]")
{
    std::mt19937 rng(5);
    int accepted = 0;
    for (int trial = 0; trial < 20000; trial++) {
        uint8_t bits[64];
        for (auto &b : bits)
            b = rng() & 1;
        uint16_t nac;
        uint8_t duid;
        if (p25_decodeNid(bits, &nac, &duid) >= 0)
            accepted++;
    }
    REQUIRE(accepted <= 2);
}

TEST_CASE("P25 Reed-Solomon matches the standard's encoders", "[p25][coding]")
{
    /* First and last rows of the generator matrices (MMDVMHost, octal) */
    uint8_t a[24] = { 1 };
    p25_rsEncode(a, 24, 12);
    const uint8_t pa[12] = { 062, 044, 003, 025, 014, 016,
                             027, 003, 053, 004, 036, 047 };
    REQUIRE(memcmp(&a[12], pa, 12) == 0);

    uint8_t b[24] = { 0 };
    b[15] = 1;
    p25_rsEncode(b, 24, 16);
    const uint8_t pb[8] = { 067, 075, 045, 060, 057, 024, 006, 026 };
    REQUIRE(memcmp(&b[16], pb, 8) == 0);

    uint8_t c[36] = { 1 };
    p25_rsEncode(c, 36, 20);
    const uint8_t pc[16] = { 074, 037, 034, 006, 002, 007, 044, 064,
                             026, 014, 026, 044, 054, 013, 077, 005 };
    REQUIRE(memcmp(&c[20], pc, 16) == 0);
}

TEST_CASE("P25 Reed-Solomon corrects up to t errors", "[p25][coding]")
{
    std::mt19937 rng(11);
    const unsigned codes[3][2] = { { 24, 12 }, { 24, 16 }, { 36, 20 } };
    for (auto &nk : codes) {
        unsigned n = nk[0], k = nk[1], t = (n - k) / 2;
        for (int trial = 0; trial < 500; trial++) {
            uint8_t cw[36], rx[36];
            for (unsigned i = 0; i < k; i++)
                cw[i] = rng() & 0x3F;
            p25_rsEncode(cw, n, k);
            memcpy(rx, cw, n);
            unsigned ne = trial % (t + 1);
            std::vector<unsigned> pos(n);
            for (unsigned i = 0; i < n; i++)
                pos[i] = i;
            std::shuffle(pos.begin(), pos.end(), rng);
            for (unsigned e = 0; e < ne; e++)
                rx[pos[e]] ^= (uint8_t)(1 + rng() % 63);
            REQUIRE(p25_rsDecode(rx, n, k) == (int)ne);
            REQUIRE(memcmp(rx, cw, n) == 0);
        }
    }
}

TEST_CASE("P25 Golay and Hamming codes", "[p25][coding]")
{
    std::mt19937 rng(13);
    for (int trial = 0; trial < 3000; trial++) {
        uint16_t d = rng() & 0xFFF;
        uint32_t c = p25_golay24Encode(d);
        int ne = trial % 4;
        uint32_t e = 0;
        while (__builtin_popcount(e) < ne)
            e |= 1u << (rng() % 24);
        uint16_t out;
        REQUIRE(p25_golay24Decode(c ^ e, &out) == ne);
        REQUIRE(out == d);

        uint8_t d6 = rng() & 0x3F;
        uint32_t c18 = p25_golay18Encode(d6);
        uint32_t e18 = 0;
        while (__builtin_popcount(e18) < ne)
            e18 |= 1u << (rng() % 18);
        uint8_t o6;
        REQUIRE(p25_golay18Decode(c18 ^ e18, &o6) >= 0);
        REQUIRE(o6 == d6);

        uint16_t h = p25_hamming10Encode(d6);
        uint16_t he = (trial % 11 == 10) ? 0 : (uint16_t)(1u << (trial % 10));
        REQUIRE(p25_hamming10Decode(h ^ he, &o6) == (he ? 1 : 0));
        REQUIRE(o6 == d6);
    }
    /* Golay(24,12) of 1, as MMDVMHost's table */
    REQUIRE(p25_golay24Encode(1) == 0x0018EB);
}

TEST_CASE("P25 CRC-CCITT", "[p25][coding]")
{
    /* Initial 0, inverted: the inverse of CRC-16/XMODEM's check value */
    const uint8_t s[] = "123456789";
    REQUIRE(p25_crc16(s, 9) == (uint16_t)~0x31C3);
}

TEST_CASE("P25 trellis codes decode through noise", "[p25][coding]")
{
    std::mt19937 rng(17);
    std::normal_distribution<double> g(0, 1);
    for (int trial = 0; trial < 300; trial++) {
        uint8_t in[18], out[18];
        for (auto &b : in)
            b = rng() & 0xFF;
        int8_t sym[98];
        bool half = trial & 1;
        if (half)
            p25_trellis12Encode(in, sym);
        else
            p25_trellis34Encode(in, sym);
        /* Noise, and a few symbols wrong outright */
        for (auto &s : sym) {
            double v = s + 10.0 * g(rng);
            s = (int8_t)std::max(-127.0, std::min(127.0, v));
        }
        /* One symbol wrong outright (the 3/4 code has less to spare) */
        if (half) {
            unsigned at = rng() % 98;
            sym[at] = (int8_t)-sym[at];
        }
        if (half) {
            p25_trellis12Decode(sym, out);
            REQUIRE(memcmp(in, out, 12) == 0);
        } else {
            p25_trellis34Decode(sym, out);
            REQUIRE(memcmp(in, out, 18) == 0);
        }
    }
}

TEST_CASE("P25 link layer names a call from its symbols", "[p25][link]")
{
    static p25Link l;
    Seen seen;
    p25Link_init(&l, onEvent, &seen);

    CallSpec c;
    c.opts = 0x80; /* Emergency */
    std::vector<std::vector<uint8_t>> voice;
    feedSymbols(l, callFrames(c, voice));

    REQUIRE(countCalls(seen, P25_CALL_START) == 1);
    REQUIRE(countCalls(seen, P25_CALL_END) == 1);
    REQUIRE(seen.calls.front().dst == c.tg);
    REQUIRE_FALSE(seen.calls.front().ids); /* The header has no source */
    REQUIRE(seen.calls.front().encKnown);
    REQUIRE_FALSE(seen.calls.front().encrypted);
    const p25Call *e = lastCall(seen);
    REQUIRE(e->ids);
    REQUIRE(e->group);
    REQUIRE(e->src == c.src);
    REQUIRE(e->dst == c.tg);
    REQUIRE(e->nac == c.nac);
    REQUIRE(e->emergency);
    REQUIRE(seen.voice.size() == voice.size());
    for (size_t i = 0; i < voice.size(); i++)
        REQUIRE(seen.voice[i] == voice[i]);
}

TEST_CASE("P25 receiver: a call through C4FM", "[p25][link]")
{
    struct Case {
        const char *name;
        Channel ch;
    };
    Case cases[4];
    cases[0].name = "clean";
    cases[1].name = "inverted, DC offset";
    cases[1].ch.invert = true;
    cases[1].ch.dc = 1500;
    cases[2].name = "noise";
    cases[2].ch.noise = 300;
    cases[3].name = "weak and noisy, DC";
    cases[3].ch.level = 1200;
    cases[3].ch.noise = 260;
    cases[3].ch.dc = -700;

    for (auto &cs : cases) {
        SECTION(cs.name)
        {
            static p25Link l;
            Seen seen;
            p25Link_init(&l, onEvent, &seen);
            CallSpec c;
            c.supers = 3;
            c.tdulc = true;
            std::vector<std::vector<uint8_t>> voice;
            std::vector<uint8_t> sym = callFrames(c, voice);
            /* Idle noise before and after */
            std::vector<uint8_t> pre(400), post(400);
            std::mt19937 r(9);
            for (auto &d : pre)
                d = r() & 3;
            for (auto &d : post)
                d = r() & 3;
            std::vector<uint8_t> all = pre;
            all.insert(all.end(), sym.begin(), sym.end());
            all.insert(all.end(), post.begin(), post.end());
            feedSamples(l, modulate(all, cs.ch));

            REQUIRE(seen.locks >= 1);
            REQUIRE(countCalls(seen, P25_CALL_START) == 1);
            REQUIRE(countCalls(seen, P25_CALL_END) == 1);
            const p25Call *e = lastCall(seen);
            REQUIRE(e->ids);
            REQUIRE(e->src == c.src);
            REQUIRE(e->dst == c.tg);
            REQUIRE(seen.voice.size() == voice.size());
            int errs = 0;
            for (size_t i = 0; i < voice.size(); i++)
                errs += bitErrors(seen.voice[i], voice[i]);
            INFO("voice bit errors " << errs << " of "
                                     << voice.size() * P25_IMBE_BITS
                                     << ", symbol error " << l.error);
            /* The vocoder's own FEC copes with a few */
            REQUIRE(errs <= (int)(voice.size() * P25_IMBE_BITS / 100));
            REQUIRE(l.demod.inverted == cs.ch.invert);
        }
    }
}

TEST_CASE("P25 receiver: late entry, and encrypted speech held back",
          "[p25][link]")
{
    static p25Link l;
    Seen seen;
    p25Link_init(&l, onEvent, &seen);
    CallSpec c;
    c.header = false;
    c.encrypted = true;
    std::vector<std::vector<uint8_t>> voice;
    std::vector<uint8_t> sym = callFrames(c, voice);
    /* Joined in the middle of the first LDU1: its sync missed */
    std::vector<uint8_t> cut(sym.begin() + 300, sym.end());
    std::vector<uint8_t> pre(200, 0);
    pre.insert(pre.end(), cut.begin(), cut.end());
    feedSamples(l, modulate(pre, Channel()));

    REQUIRE(countCalls(seen, P25_CALL_START) == 1);
    REQUIRE(seen.calls.front().lateEntry);
    const p25Call *e = lastCall(seen);
    REQUIRE(e->ids);
    REQUIRE(e->encKnown);
    REQUIRE(e->encrypted);
    REQUIRE(e->algId == 0x84);
    REQUIRE(e->keyId == 0x1234);
    /* Every frame heard came out marked encrypted */
    REQUIRE(seen.voice.size() == voice.size() - P25_LDU_VOICE);
    for (bool enc : seen.voiceEnc)
        REQUIRE(enc);
}

TEST_CASE("P25 receiver: a control channel's trunking blocks", "[p25][link]")
{
    static p25Link l;
    Seen seen;
    p25Link_init(&l, onEvent, &seen);

    std::vector<uint8_t> all(300, 2);
    std::vector<std::vector<uint8_t>> sent;
    std::mt19937 rng(21);
    uint8_t buf[360];
    for (int f = 0; f < 30; f++) {
        unsigned n = 1 + f % 3;
        uint8_t tsbk[3][P25_TSBK_BYTES];
        for (unsigned b = 0; b < n; b++) {
            for (auto &x : tsbk[b])
                x = rng() & 0xFF;
            tsbk[b][0] &= 0x3F;
            tsbk[b][0] |= (b == n - 1) ? 0x80 : 0;
            uint16_t crc = p25_crc16(tsbk[b], 10);
            tsbk[b][10] = (uint8_t)(crc >> 8);
            tsbk[b][11] = (uint8_t)crc;
            sent.emplace_back(tsbk[b], tsbk[b] + 12);
        }
        unsigned len = p25Tx_tsdu(0x3A1, tsbk, n, buf);
        all.insert(all.end(), buf, buf + len);
    }
    all.insert(all.end(), 300, 2);
    Channel ch;
    ch.noise = 200;
    feedSamples(l, modulate(all, ch));

    REQUIRE(seen.tsbks.size() == sent.size());
    for (size_t i = 0; i < sent.size(); i++)
        REQUIRE(seen.tsbks[i] == sent[i]);
    REQUIRE(l.nac == 0x3A1);
    REQUIRE(countCalls(seen, P25_CALL_START) == 0);
    /* C4FM, read as such (P25Demod.h) */
    REQUIRE(l.lsmFrames == 0);
}

TEST_CASE("P25 receiver: a simulcast (LSM) control channel", "[p25][link]")
{
    static p25Link l;
    Seen seen;
    p25Link_init(&l, onEvent, &seen);

    std::vector<uint8_t> all(300, 2);
    std::vector<std::vector<uint8_t>> sent;
    std::mt19937 rng(33);
    uint8_t buf[360];
    for (int f = 0; f < 30; f++) {
        uint8_t tsbk[3][P25_TSBK_BYTES];
        for (unsigned b = 0; b < 3; b++) {
            for (auto &x : tsbk[b])
                x = rng() & 0xFF;
            tsbk[b][0] &= 0x3F;
            tsbk[b][0] |= (b == 2) ? 0x80 : 0;
            uint16_t crc = p25_crc16(tsbk[b], 10);
            tsbk[b][10] = (uint8_t)(crc >> 8);
            tsbk[b][11] = (uint8_t)crc;
            sent.emplace_back(tsbk[b], tsbk[b] + 12);
        }
        unsigned len = p25Tx_tsdu(0x1A1, tsbk, 3, buf);
        all.insert(all.end(), buf, buf + len);
    }
    all.insert(all.end(), 300, 2);
    Channel ch;
    ch.noise = 200;
    ch.dc = -400;
    ch.invert = true;
    feedSamples(l, modulateLsm(all, ch));

    REQUIRE(seen.tsbks.size() == sent.size());
    for (size_t i = 0; i < sent.size(); i++)
        REQUIRE(seen.tsbks[i] == sent[i]);
    REQUIRE(l.nac == 0x1A1);
    REQUIRE(l.demod.inverted);
}

/* ------------------------------------------------------------------------
 * Trunking
 */
namespace
{

/** Put a field in a TSBK as OP25 reads it (bits from the LSB of byte 11) */
void putField(uint8_t b[12], unsigned shift, unsigned width, uint32_t v)
{
    for (unsigned i = 0; i < width; i++) {
        unsigned bit = shift + i;
        unsigned byte = 11 - bit / 8;
        if ((v >> i) & 1)
            b[byte] |= (uint8_t)(1u << (bit % 8));
        else
            b[byte] &= (uint8_t) ~(1u << (bit % 8));
    }
}

void tsbkStart(uint8_t b[12], uint8_t opcode, uint8_t mfid = 0)
{
    memset(b, 0, 12);
    b[0] = opcode;
    b[1] = mfid;
}

/* Band 1: FDMA from 851.00625 MHz every 6.25 kHz, units 45 MHz below;
 * band 2: TDMA, 2 slots, from 852.0 MHz every 12.5 kHz */
void idenVu(uint8_t b[12])
{
    tsbkStart(b, P25_TSBK_IDEN_UP);
    putField(b, 76, 4, 1);
    putField(b, 67, 9, 0x05);        /* Bandwidth */
    putField(b, 58, 9, 45000 / 250); /* Sign 0: below */
    putField(b, 48, 10, 6250 / 125);
    putField(b, 16, 32, 851006250 / 5);
}

void idenTdma(uint8_t b[12])
{
    tsbkStart(b, P25_TSBK_IDEN_UP_TDMA);
    putField(b, 76, 4, 2);
    putField(b, 72, 4, 3); /* 2 slots */
    putField(b, 58, 14, 0x2000 | 10);
    putField(b, 48, 10, 12500 / 125);
    putField(b, 16, 32, 852000000 / 5);
}

void grant(uint8_t b[12], uint16_t ch, uint16_t tg, uint32_t src,
           uint8_t opts = 0)
{
    tsbkStart(b, P25_TSBK_GRP_V_CH_GRANT);
    putField(b, 72, 8, opts);
    putField(b, 56, 16, ch);
    putField(b, 40, 16, tg);
    putField(b, 16, 24, src);
}

void rfss(uint8_t b[12])
{
    tsbkStart(b, P25_TSBK_RFSS_STS_BCST);
    putField(b, 56, 12, 0x3AB);
    putField(b, 48, 8, 2);
    putField(b, 40, 8, 7);
    putField(b, 24, 16, 0x1001);
}

void netSts(uint8_t b[12])
{
    tsbkStart(b, P25_TSBK_NET_STS_BCST);
    putField(b, 52, 20, 0xBEE00);
    putField(b, 40, 12, 0x3AB);
    putField(b, 24, 16, 0x1001);
}

struct TrunkSeen {
    p25Trunk *t;
    std::vector<p25TrunkAction> actions;
    long long now = 1000;
};

void onTrunkEvent(void *user, const p25Event *ev)
{
    TrunkSeen *s = (TrunkSeen *)user;
    if (ev->type != P25_EV_TSBK)
        return;
    p25Tsbk m;
    if (!p25Trunk_parseTsbk(ev->u.tsbk.block, &m))
        return;
    p25TrunkAction a = p25Trunk_control(s->t, &m, ev->nac, true, false, s->now);
    if (a != P25_TRUNK_STAY)
        s->actions.push_back(a);
}

} // namespace

TEST_CASE("P25 trunking blocks read as sent", "[p25][trunk]")
{
    uint8_t b[12];
    p25Tsbk m;

    grant(b, 0x1005, 100, 5000, 0x80);
    REQUIRE(p25Trunk_parseTsbk(b, &m));
    REQUIRE(m.nGrants == 1);
    REQUIRE(m.grant[0].channel == 0x1005);
    REQUIRE(m.grant[0].dst == 100);
    REQUIRE(m.grant[0].src == 5000);
    REQUIRE(m.grant[0].opts == 0x80);
    REQUIRE(m.grant[0].group);

    idenVu(b);
    REQUIRE(p25Trunk_parseTsbk(b, &m));
    REQUIRE(m.band == 1);
    REQUIRE(m.bandInfo.baseHz == 851006250);
    REQUIRE(m.bandInfo.spacingHz == 6250);
    REQUIRE(m.bandInfo.txOffsetHz == -45000000);
    REQUIRE(m.bandInfo.slots == 1);

    idenTdma(b);
    REQUIRE(p25Trunk_parseTsbk(b, &m));
    REQUIRE(m.band == 2);
    REQUIRE(m.bandInfo.slots == 2);
    REQUIRE(m.bandInfo.baseHz == 852000000);
    REQUIRE(m.bandInfo.txOffsetHz == 10 * 12500);

    netSts(b);
    REQUIRE(p25Trunk_parseTsbk(b, &m));
    REQUIRE(m.wacn == 0xBEE00);
    REQUIRE(m.sysid == 0x3AB);

    /* An update with two grants */
    tsbkStart(b, P25_TSBK_GRP_V_CH_GRANT_UPDT);
    putField(b, 64, 16, 0x1003);
    putField(b, 48, 16, 300);
    putField(b, 32, 16, 0x1009);
    putField(b, 16, 16, 301);
    REQUIRE(p25Trunk_parseTsbk(b, &m));
    REQUIRE(m.nGrants == 2);
    REQUIRE(m.grant[1].channel == 0x1009);
    REQUIRE(m.grant[1].dst == 301);

    /* Encrypted (protected) blocks are not read */
    grant(b, 0x1005, 100, 5000);
    b[0] |= 0x40;
    REQUIRE_FALSE(p25Trunk_parseTsbk(b, &m));
}

TEST_CASE("P25 trunking: follows FDMA grants, names Phase 2 ones",
          "[p25][trunk]")
{
    static p25Link l;
    static p25Trunk t;
    memset(&t, 0, sizeof(t));
    p25Trunk_init(&t, 851012500);
    TrunkSeen seen;
    seen.t = &t;
    p25Link_init(&l, onTrunkEvent, &seen);

    uint8_t blk[3][12];
    std::vector<uint8_t> all(300, 2);
    uint8_t buf[360];
    auto send = [&](unsigned n) {
        unsigned len = p25Tx_tsdu(0x293, blk, n, buf);
        all.insert(all.end(), buf, buf + len);
    };
    idenVu(blk[0]);
    idenTdma(blk[1]);
    rfss(blk[2]);
    send(3);
    netSts(blk[0]);
    send(1);
    /* Phase 2 first: named, not followed */
    grant(blk[0], 0x2007, 200, 6000);
    send(1);
    grant(blk[0], 0x1005, 100, 5000);
    send(1);
    all.insert(all.end(), 300, 2);
    feedSamples(l, modulate(all, Channel()));

    REQUIRE(t.ccSeen);
    REQUIRE(t.siteKnown);
    REQUIRE(t.netKnown);
    REQUIRE(t.wacn == 0xBEE00);
    REQUIRE(t.sysid == 0x3AB);
    REQUIRE(t.rfss == 2);
    REQUIRE(t.site == 7);
    REQUIRE(t.tdmaSite);

    REQUIRE(t.tdma.at != 0);
    REQUIRE(t.tdma.grant.dst == 200);
    REQUIRE(t.tdma.hz == 852000000 + 3 * 12500);
    REQUIRE(t.tdma.slot == 1);

    REQUIRE(seen.actions.size() == 1);
    REQUIRE(seen.actions[0] == P25_TRUNK_FOLLOW);
    REQUIRE(t.away);
    REQUIRE(p25Trunk_target(&t) == 851006250 + 5 * 6250);
    REQUIRE(t.call.dst == 100);
    REQUIRE(t.call.src == 5000);
}

TEST_CASE("P25 trunking: back to the control channel", "[p25][trunk]")
{
    static p25Trunk t;
    memset(&t, 0, sizeof(t));
    p25Trunk_init(&t, 851012500);
    p25Tsbk iden, g;
    uint8_t b[12];
    idenVu(b);
    REQUIRE(p25Trunk_parseTsbk(b, &iden));
    grant(b, 0x1005, 100, 5000);
    REQUIRE(p25Trunk_parseTsbk(b, &g));

    long long now = 1000;
    p25Trunk_control(&t, &iden, 0x293, true, false, now);

    /* No signal there */
    REQUIRE(p25Trunk_control(&t, &g, 0x293, true, false, now)
            == P25_TRUNK_FOLLOW);
    REQUIRE(p25Trunk_tick(&t, now + P25_TRUNK_ACQUIRE_MS - 1)
            == P25_TRUNK_STAY);
    REQUIRE(p25Trunk_tick(&t, now + P25_TRUNK_ACQUIRE_MS + 1)
            == P25_TRUNK_RETURN);
    REQUIRE(p25Trunk_target(&t) == 851012500);

    /* A call that ends with a terminator */
    now += 5000;
    REQUIRE(p25Trunk_control(&t, &g, 0x293, true, false, now)
            == P25_TRUNK_FOLLOW);
    p25Trunk_traffic(&t, true, true, false, now + 100);
    REQUIRE(p25Trunk_tick(&t, now + 1000) == P25_TRUNK_STAY);
    p25Trunk_traffic(&t, true, false, true, now + 1500);
    REQUIRE(p25Trunk_tick(&t, now + 1500 + P25_TRUNK_END_MS + 1)
            == P25_TRUNK_RETURN);

    /* Left on the keypad: not followed again while its grants go on */
    now += 5000;
    REQUIRE(p25Trunk_control(&t, &g, 0x293, true, false, now)
            == P25_TRUNK_FOLLOW);
    REQUIRE(p25Trunk_leave(&t, now + 10) == P25_TRUNK_RETURN);
    REQUIRE(p25Trunk_control(&t, &g, 0x293, true, false, now + 1000)
            == P25_TRUNK_STAY);
    REQUIRE(p25Trunk_control(&t, &g, 0x293, true, false,
                             now + 1000 + P25_TRUNK_SKIP_MS + 1)
            == P25_TRUNK_FOLLOW);

    /* Encrypted grants, hidden by the settings; following turned off */
    now += 20000;
    p25Trunk_leave(&t, now);
    t.skipOn = false;
    grant(b, 0x1006, 101, 5001, 0x40);
    p25Tsbk ge;
    REQUIRE(p25Trunk_parseTsbk(b, &ge));
    REQUIRE(p25Trunk_control(&t, &ge, 0x293, true, true, now)
            == P25_TRUNK_STAY);
    REQUIRE(p25Trunk_control(&t, &ge, 0x293, false, false, now)
            == P25_TRUNK_STAY);
    REQUIRE(p25Trunk_control(&t, &ge, 0x293, true, false, now + 10000)
            == P25_TRUNK_FOLLOW);
}

TEST_CASE("P25 trunking: an encrypted talkgroup's updates", "[p25][trunk]")
{
    static p25Trunk t;
    memset(&t, 0, sizeof(t));
    p25Trunk_init(&t, 851012500);
    uint8_t b[12];
    p25Tsbk iden, enc, clear, upd;
    idenVu(b);
    REQUIRE(p25Trunk_parseTsbk(b, &iden));
    grant(b, 0x1006, 303, 5001, 0x40);
    REQUIRE(p25Trunk_parseTsbk(b, &enc));
    grant(b, 0x1006, 303, 5001, 0);
    REQUIRE(p25Trunk_parseTsbk(b, &clear));
    /* An update: talkgroup 303 on channel 0x1007, no service options */
    tsbkStart(b, P25_TSBK_GRP_V_CH_GRANT_UPDT);
    putField(b, 64, 16, 0x1007);
    putField(b, 48, 16, 303);
    REQUIRE(p25Trunk_parseTsbk(b, &upd));
    REQUIRE(!upd.grant[0].optsKnown);
    REQUIRE(enc.grant[0].optsKnown);

    long long now = 1000;
    p25Trunk_control(&t, &iden, 0x293, true, false, now);
    /* Not known yet: followed */
    REQUIRE(p25Trunk_control(&t, &upd, 0x293, true, true, now)
            == P25_TRUNK_FOLLOW);
    REQUIRE(!(t.call.opts & 0x40));
    p25Trunk_leave(&t, now);
    t.skipOn = false;

    /* Granted encrypted: its updates are taken as encrypted */
    REQUIRE(p25Trunk_control(&t, &enc, 0x293, true, true, now)
            == P25_TRUNK_STAY);
    t.skipOn = false;
    REQUIRE(p25Trunk_control(&t, &upd, 0x293, true, true, now)
            == P25_TRUNK_STAY);
    t.skipOn = false;
    REQUIRE(p25Trunk_control(&t, &upd, 0x293, true, false, now)
            == P25_TRUNK_FOLLOW);
    REQUIRE((t.call.opts & 0x40));
    p25Trunk_leave(&t, now);
    t.skipOn = false;

    /* Kept over a restart on the same control channel */
    p25Trunk_init(&t, 851012500);
    p25Trunk_control(&t, &iden, 0x293, true, false, now);
    REQUIRE(p25Trunk_control(&t, &upd, 0x293, true, true, now)
            == P25_TRUNK_STAY);
    t.skipOn = false;

    /* Granted clear again: updates clear */
    REQUIRE(p25Trunk_control(&t, &clear, 0x293, true, true, now)
            == P25_TRUNK_FOLLOW);
    p25Trunk_leave(&t, now);
    t.skipOn = false;
    REQUIRE(p25Trunk_control(&t, &upd, 0x293, true, true, now)
            == P25_TRUNK_FOLLOW);
    REQUIRE(!(t.call.opts & 0x40));
}

TEST_CASE("P25 status: calls shown, stopped and remembered", "[p25][status]")
{
    p25Status_reset(851012500);
    p25Status_setFilter(true, true);
    p25Event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = P25_EV_CALL;
    ev.u.call.what = P25_CALL_START;
    ev.u.call.call.ids = true;
    ev.u.call.call.group = true;
    ev.u.call.call.dst = 100;
    ev.u.call.call.src = 5000;
    ev.u.call.call.encKnown = true;
    REQUIRE(p25Status_onEvent(&ev, 1000));

    p25Status s;
    p25_getStatus(&s);
    REQUIRE(p25_shownCall(&s, 1000) == &s.current);

    /* Red: silent until it ends */
    REQUIRE(p25Status_stopCall(1100));
    p25Event v;
    memset(&v, 0, sizeof(v));
    v.type = P25_EV_VOICE;
    REQUIRE_FALSE(p25Status_onEvent(&v, 1200));
    ev.u.call.what = P25_CALL_END;
    REQUIRE_FALSE(p25Status_onEvent(&ev, 1300));
    p25_getStatus(&s);
    REQUIRE(s.nRecent >= 1);
    REQUIRE(s.recent[0].call.dst == 100);
    REQUIRE(p25_shownCall(&s, 1300) == nullptr);

    /* An encrypted call: hidden by the settings */
    ev.u.call.what = P25_CALL_START;
    ev.u.call.call.dst = 200;
    ev.u.call.call.encKnown = true;
    ev.u.call.call.encrypted = true;
    REQUIRE_FALSE(p25Status_onEvent(&ev, 2000));
    REQUIRE_FALSE(p25Status_onEvent(&v, 2100));
    p25_getStatus(&s);
    REQUIRE_FALSE(s.current.active);
    p25Status_setFilter(false, true);
}

namespace
{
uint8_t tgTable[1024];
uint8_t tgTableFlags(uint32_t tg)
{
    return tg < 1024 ? tgTable[tg] : 0;
}
} // namespace

/* ------------------------------------------------------------------------
 * Encrypted calls hidden
 */
namespace
{

/** A grant update (no service options) of one talkgroup on a channel */
p25Tsbk update(uint16_t ch, uint16_t tg)
{
    uint8_t b[12];
    p25Tsbk m;
    tsbkStart(b, P25_TSBK_GRP_V_CH_GRANT_UPDT);
    putField(b, 64, 16, ch);
    putField(b, 48, 16, tg);
    REQUIRE(p25Trunk_parseTsbk(b, &m));
    return m;
}

p25Tsbk explicitGrant(uint16_t ch, uint16_t tg, uint8_t opts)
{
    uint8_t b[12];
    p25Tsbk m;
    grant(b, ch, tg, 5000, opts);
    REQUIRE(p25Trunk_parseTsbk(b, &m));
    return m;
}

/** A trunk on 851.0125 MHz knowing its FDMA and TDMA bands and network */
void hideSetup(p25Trunk &t, long long now)
{
    memset(&t, 0, sizeof(t));
    p25Trunk_init(&t, 851012500);
    t.tdmaOk = true;
    uint8_t b[12];
    p25Tsbk m;
    for (auto *make : { idenVu, idenTdma, netSts }) {
        make(b);
        REQUIRE(p25Trunk_parseTsbk(b, &m));
        p25Trunk_control(&t, &m, 0x293, true, true, now);
    }
}

bool follows(p25Trunk &t, const p25Tsbk &m, long long now)
{
    return p25Trunk_control(&t, &m, 0x293, true, true, now)
        == P25_TRUNK_FOLLOW;
}

} // namespace

TEST_CASE("P25 hidden: a call is not shown until known clear", "[p25][enc]")
{
    p25Status_reset(851012500);
    p25Status_setFilter(true, true);
    p25Event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = P25_EV_CALL;
    ev.u.call.what = P25_CALL_START;
    ev.u.call.call.ids = true;
    ev.u.call.call.group = true;
    ev.u.call.call.dst = 300;

    p25Status s;
    REQUIRE_FALSE(p25Status_onEvent(&ev, 1000));
    p25_getStatus(&s);
    REQUIRE_FALSE(s.current.active);

    /* Known clear: shown from then */
    ev.u.call.what = P25_CALL_UPDATE;
    ev.u.call.call.encKnown = true;
    REQUIRE(p25Status_onEvent(&ev, 1200));
    p25_getStatus(&s);
    REQUIRE(s.current.active);
    REQUIRE(s.current.start == 1200);

    /* Setting off: shown at once, as before */
    p25Status_reset(851012500);
    p25Status_setFilter(false, true);
    ev.u.call.what = P25_CALL_START;
    ev.u.call.call.encKnown = false;
    REQUIRE(p25Status_onEvent(&ev, 2000));
    p25_getStatus(&s);
    REQUIRE(s.current.active);
    p25Status_reset(851012500);
}

TEST_CASE("P25 hidden: encrypted grants leave a skipped call skipped",
          "[p25][enc]")
{
    static p25Trunk t;
    hideSetup(t, 1000);
    REQUIRE(follows(t, update(0x1005, 100), 1000));
    p25Trunk_leave(&t, 1100); /* Red */
    REQUIRE_FALSE(follows(t, explicitGrant(0x1006, 303, 0x40), 1200));
    REQUIRE_FALSE(follows(t, update(0x1005, 100), 1300));
}

TEST_CASE("P25 hidden: a talkgroup is not banned for good", "[p25][enc]")
{
    static p25Trunk t;
    hideSetup(t, 1000);
    REQUIRE(follows(t, update(0x2007, 303), 1000));
    p25Trunk_noteEncryption(&t, true, 1200); /* The voice channel says */
    REQUIRE(p25Trunk_leaveEncrypted(&t, 1300) == P25_TRUNK_RETURN);
    REQUIRE_FALSE(follows(t, update(0x2007, 303), 1400));
    /* Quiet, then another call of it, by updates only: looked at again */
    REQUIRE(follows(t, update(0x2007, 303), 20000));
}

TEST_CASE("P25 hidden: a grant without the flag on an encrypted call",
          "[p25][enc]")
{
    static p25Trunk t;
    hideSetup(t, 1000);
    REQUIRE(follows(t, explicitGrant(0x2007, 303, 0), 1000));
    p25Trunk_leaveEncrypted(&t, 1300);
    REQUIRE_FALSE(follows(t, explicitGrant(0x2007, 303, 0), 1400));
    REQUIRE_FALSE(follows(t, update(0x2007, 303), 1500));
    /* Granted clear on another channel: a new call */
    REQUIRE(follows(t, explicitGrant(0x2009, 303, 0), 1600));
}

TEST_CASE("P25 hidden: several encrypted calls, Phase 1", "[p25][enc]")
{
    static p25Trunk t;
    hideSetup(t, 1000);
    long long now = 1000;
    /* Each looked at once, left as the mode leaves a Phase 1 call */
    for (uint16_t tg : { 301, 302, 303 }) {
        REQUIRE(follows(t, update((uint16_t)(0x1001 + tg - 300), tg), now));
        p25Trunk_leaveEncrypted(&t, now + 200);
        now += 300;
    }
    for (int i = 0; i < 10; i++, now += 100)
        for (uint16_t tg : { 301, 302, 303 })
            REQUIRE_FALSE(
                follows(t, update((uint16_t)(0x1001 + tg - 300), tg), now));
    REQUIRE(follows(t, update(0x1009, 100), now));
}

TEST_CASE("P25 hidden: Phase 2 grants not known clear are not shown",
          "[p25][enc]")
{
    static p25Trunk t;
    hideSetup(t, 1000);
    p25Status_reset(851012500);
    p25Status_setFilter(true, true);
    p25Status s;
    for (const p25Tsbk &m :
         { explicitGrant(0x2007, 303, 0x40), update(0x2009, 304) }) {
        p25Trunk_control(&t, &m, 0x293, false, true, 1100);
        p25Status_setTrunk(&t, 851012500);
        p25_getStatus(&s);
        REQUIRE(p25_shownTdma(&s, 1100) == nullptr);
    }
    p25Tsbk clear = explicitGrant(0x200B, 305, 0);
    p25Trunk_control(&t, &clear, 0x293, false, true, 1200);
    p25Status_setTrunk(&t, 851012500);
    p25_getStatus(&s);
    REQUIRE(p25_shownTdma(&s, 1200) != nullptr);
    p25Status_setFilter(false, true);
}

TEST_CASE("P25 hidden: a busy encrypted talkgroup turning clear",
          "[p25][enc]")
{
    static p25Trunk t;
    hideSetup(t, 1000);
    REQUIRE(follows(t, update(0x2007, 303), 1000));
    p25Trunk_leaveEncrypted(&t, 1300);
    /* Updates without a pause: looked at again all the same */
    long long now = 1300;
    while (now + 500 - 1300 <= P25_TRUNK_ENC_RECHECK_MS) {
        now += 500;
        REQUIRE_FALSE(follows(t, update(0x2007, 303), now));
    }
    REQUIRE(follows(t, update(0x2007, 303), now + 500));
    REQUIRE_FALSE((t.call.opts & 0x40));
}

TEST_CASE("P25 hidden: time on a clear call does not forget the others",
          "[p25][enc]")
{
    static p25Trunk t;
    hideSetup(t, 1000);
    REQUIRE(follows(t, update(0x2007, 303), 1000));
    p25Trunk_leaveEncrypted(&t, 1300);
    REQUIRE(follows(t, update(0x1009, 100), 1400));
    p25Trunk_traffic(&t, true, true, false, 1500);
    p25Trunk_traffic(&t, true, true, false, 30000);
    p25Trunk_traffic(&t, true, false, true, 30000);
    REQUIRE(p25Trunk_tick(&t, 30500) == P25_TRUNK_RETURN);
    REQUIRE_FALSE(follows(t, update(0x2007, 303), 30600));
}

TEST_CASE("P25 hidden: a priority call does not take a clear one",
          "[p25][enc]")
{
    static p25Trunk t;
    hideSetup(t, 1000);
    memset(tgTable, 0, sizeof(tgTable));
    tgTable[303] = P25_TG_LISTED | 5;
    t.tgFlags = tgTableFlags;
    REQUIRE(follows(t, update(0x2007, 303), 1000));
    p25Trunk_leaveEncrypted(&t, 1300);
    REQUIRE(follows(t, update(0x1009, 100), 1400));
    p25Tsbk upd = update(0x2007, 303);
    /* However far apart they come there */
    for (long long now = 1500; now < 60000; now += 7000)
        REQUIRE(p25Trunk_voiceChannel(&t, &upd,
                                      true, now)
                == P25_TRUNK_STAY);
}

/* ------------------------------------------------------------------------
 * Phase 2
 */
namespace
{

struct P2Seen {
    std::vector<std::vector<uint8_t>> voice[2];
    std::vector<int> duids[2];
    std::vector<std::vector<uint8_t>> macs[2];
    int locks = 0, unlocks = 0;
};

void onP2Event(void *user, const p25p2Event *ev)
{
    P2Seen *s = (P2Seen *)user;
    switch (ev->type) {
        case P25P2_EV_LOCK:
            (ev->u.lock.locked ? s->locks : s->unlocks)++;
            break;
        case P25P2_EV_BURST:
            s->duids[ev->u.burst.channel].push_back(ev->u.burst.duid);
            break;
        case P25P2_EV_VOICE:
            s->voice[ev->u.voice.channel].emplace_back(
                ev->u.voice.bits, ev->u.voice.bits + P25P2_FRAME_BITS);
            break;
        case P25P2_EV_MAC:
            s->macs[ev->u.mac.channel].emplace_back(
                ev->u.mac.bytes, ev->u.mac.bytes + ev->u.mac.len);
            break;
    }
}

const bool p2SyncSlot[12] = { false, false, true,  true,  false, false,
                              true,  true,  false, false, true,  true };

/** Timeslots of a Phase 2 channel: voice (4V, 2V in the channel's last
 *  timeslot of the superframe) on channel 0, SACCH on channel 1 */
std::vector<uint8_t> p2Superframes(unsigned n, const uint8_t *mask,
                                   std::vector<std::vector<uint8_t>> &sent,
                                   std::mt19937 &rng,
                                   const uint8_t *mac = nullptr)
{
    std::vector<uint8_t> out;
    for (unsigned sf = 0; sf < n; sf++) {
        for (unsigned s = 0; s < P25P2_SUPERFRAME_SLOTS; s++) {
            uint8_t d[P25P2_SLOT_SYMBOLS];
            for (auto &x : d)
                x = rng() & 3;
            uint64_t isch = p2SyncSlot[s] ? P25P2_SYNC :
                                            p25p2_ischEncode(((s % 4) << 5)
                                                             | ((s / 4) << 3));
            for (int k = 0; k < P25P2_SYNC_SYMBOLS; k++)
                d[k] = (isch >> (2 * (19 - k))) & 3;
            uint8_t ch = p25p2_channelOf(s);
            unsigned duid = (ch == 1) ? P25P2_DUID_SACCH :
                            (s == 11) ? P25P2_DUID_2V :
                                        P25P2_DUID_4V;
            if (ch == 1 && mac != nullptr) {
                /* A scrambled FACCH */
                duid = P25P2_DUID_FACCH_S;
                p25p2_macEncode(mac, true, d);
                for (unsigned k = P25P2_SYNC_SYMBOLS; k < P25P2_SLOT_SYMBOLS;
                     k++)
                    d[k] ^= mask[s * P25P2_SLOT_SYMBOLS + k - 10];
            }
            unsigned frames = (duid == P25P2_DUID_4V) ? 4 :
                              (duid == P25P2_DUID_2V) ? 2 :
                                                        0;
            for (unsigned f = 0; f < frames; f++) {
                std::vector<uint8_t> bits(P25P2_FRAME_BITS);
                for (auto &b : bits)
                    b = rng() & 1;
                sent.push_back(bits);
                for (unsigned i = 0; i < P25P2_FRAME_BITS / 2; i++) {
                    unsigned k = p25p2_voiceAt[f] + i;
                    uint8_t v = (uint8_t)((bits[2 * i] << 1) | bits[2 * i + 1]);
                    d[k] = v ^ mask[s * P25P2_SLOT_SYMBOLS + k - 10];
                }
            }
            static const uint8_t duidAt[4] = { 20, 57, 142, 179 };
            uint8_t cw = p25p2_duidEncode(duid);
            for (int i = 0; i < 4; i++)
                d[duidAt[i]] = (cw >> (2 * (3 - i))) & 3;
            out.insert(out.end(), d, d + P25P2_SLOT_SYMBOLS);
        }
    }
    return out;
}

} // namespace

TEST_CASE("P25 Phase 2 ISCH and DUID codes", "[p25][p2]")
{
    for (unsigned v = 0; v < 128; v++) {
        uint64_t cw = p25p2_ischEncode(v);
        int err = -1;
        REQUIRE(p25p2_ischDecode(cw, &err) == (int)v);
        REQUIRE(err == 0);
        /* Bit errors, within its distance of 16 */
        uint64_t bad = cw ^ 0x8000000001ULL ^ (1ULL << 7) ^ (1ULL << 20)
                     ^ (1ULL << 33);
        REQUIRE(p25p2_ischDecode(bad, &err) == (int)v);
        REQUIRE(err == 5);
    }
    REQUIRE(p25p2_ischDecode(P25P2_SYNC, NULL) == -2);
    for (unsigned d = 0; d < 16; d++) {
        uint8_t cw = p25p2_duidEncode(d);
        REQUIRE(p25p2_duidDecode(cw) == (int)d);
        for (int b = 0; b < 8; b++)
            REQUIRE(p25p2_duidDecode(cw ^ (1u << b)) == (int)d);
    }
}

TEST_CASE("P25 Phase 2 scrambling sequence", "[p25][p2]")
{
    static uint8_t a[2160], b[2160];
    p25p2_mask(0xBEE00, 0x1AC, 0x1A1, a);
    p25p2_mask(0xBEE00, 0x1AC, 0x1A2, b);
    REQUIRE(memcmp(a, b, sizeof(a)) != 0);
    /* Balanced, not stuck */
    unsigned count[4] = { 0, 0, 0, 0 };
    for (auto x : a) {
        REQUIRE(x < 4);
        count[x]++;
    }
    for (auto c : count) {
        REQUIRE(c > 400);
        REQUIRE(c < 680);
    }
}

TEST_CASE("P25 Phase 2 receiver: voice frames through H-DQPSK", "[p25][p2]")
{
    static p25p2Rx r;
    static uint8_t mask[2160];
    P2Seen seen;
    p25p2_init(&r, onP2Event, &seen);
    p25p2_setSystem(&r, 0xBEE00, 0x1AC, 0x1A1);
    p25p2_mask(0xBEE00, 0x1AC, 0x1A1, mask);

    std::mt19937 rng(7);
    std::vector<std::vector<uint8_t>> sent;
    std::vector<uint8_t> all;
    for (int i = 0; i < 200; i++)
        all.push_back(rng() & 3);
    std::vector<uint8_t> sf = p2Superframes(6, mask, sent, rng);
    all.insert(all.end(), sf.begin(), sf.end());

    Channel ch;
    ch.noise = 150;
    ch.dc = 300;
    ch.invert = true;
    std::vector<int16_t> x = modulateLsm(all, ch, 8);
    /* Then nothing: the lock goes */
    x.insert(x.end(), 48000, 0);
    for (size_t i = 0; i < x.size(); i += 1440)
        p25p2_process(&r, &x[i],
                      (unsigned)std::min<size_t>(1440, x.size() - i));

    REQUIRE(seen.locks == 1);
    REQUIRE(seen.unlocks == 1);
    REQUIRE(seen.voice[1].empty());
    /* -1: the timeslots read after the carrier went, until the lock goes */
    for (int d : seen.duids[1])
        REQUIRE((d == P25P2_DUID_SACCH || d == -1));
    /* The first superframe may be missed while the slots are not known */
    REQUIRE(seen.voice[0].size() >= sent.size() - 18);
    size_t skip = sent.size() - seen.voice[0].size();
    for (size_t i = 0; i < seen.voice[0].size(); i++)
        REQUIRE(seen.voice[0][i] == sent[skip + i]);
}

TEST_CASE("P25 Reed-Solomon (63,35) with erasures", "[p25][coding]")
{
    std::mt19937 rng(11);
    for (int trial = 0; trial < 200; trial++) {
        uint8_t cw[63];
        for (int i = 0; i < 35; i++)
            cw[i] = rng() & 0x3F;
        p25_rsEncode(cw, 63, 35);
        uint8_t sent[63];
        memcpy(sent, cw, sizeof(cw));
        /* Punctured like the FACCH: 9 erasures, then up to 9 errors */
        uint8_t eras[9];
        for (int i = 0; i < 9; i++) {
            eras[i] = (uint8_t)(54 + i);
            cw[54 + i] = rng() & 0x3F;
        }
        int nErr = trial % 10;
        for (int e = 0; e < nErr; e++)
            cw[rng() % 54] ^= (uint8_t)(1 + rng() % 63);
        int r = p25_rs63Decode(cw, 28, eras, 9);
        REQUIRE(r >= 0);
        REQUIRE(memcmp(cw, sent, 63) == 0);
    }
    /* Too many: refused, the word left as it was */
    uint8_t cw[63] = { 0 };
    p25_rsEncode(cw, 63, 35);
    for (int i = 0; i < 15; i++)
        cw[i * 4] ^= 0x15;
    uint8_t before[63];
    memcpy(before, cw, 63);
    REQUIRE(p25_rs63Decode(cw, 28, nullptr, 0) < 0);
    REQUIRE(memcmp(cw, before, 63) == 0);
}

TEST_CASE("P25 Phase 2 MAC messages read", "[p25][p2]")
{
    /* MAC_PTT: talker 0x123456 to group 0x0321, algorithm 0xAA, key 0x1001 */
    uint8_t ptt[18] = { 0x24, 1,    2,    3,    4,    5,    6,    7,    8,
                        9,    0xAA, 0x10, 0x01, 0x12, 0x34, 0x56, 0x03, 0x21 };
    p25p2Mac m;
    REQUIRE(p25p2_parseMac(ptt, 18, &m));
    REQUIRE(m.pdu == P25P2_MAC_PTT);
    REQUIRE(m.src == 0x123456);
    REQUIRE(m.group == 0x321);
    REQUIRE(m.algId == 0xAA);
    REQUIRE(m.keyId == 0x1001);

    /* MAC_ACTIVE: who talks (encrypted), a neighbour site */
    uint8_t active[21] = { 0x9C, 0x01, 0x44, 0x01, 0x2E, 0x04, 0xBA,
                           0xFA, 0x7C, 0x00, 0x33, 0xAB, 0x01, 0x05,
                           0x10, 0x07, 0x70, 0x00, 0x00, 0x00, 0x00 };
    REQUIRE(p25p2_parseMac(active, 21, &m));
    REQUIRE(m.pdu == P25P2_MAC_ACTIVE);
    REQUIRE(m.user);
    REQUIRE(m.userGroup);
    REQUIRE(m.userOpts == 0x44);
    REQUIRE(m.userDst == 0x12E);
    REQUIRE(m.userSrc == 0x04BAFA);
    REQUIRE(m.nTsbk == 1);
    p25Tsbk adj;
    REQUIRE(p25Trunk_parseTsbk(m.tsbk[0], &adj));
    REQUIRE(adj.opcode == P25_TSBK_ADJ_STS_BCST);
    REQUIRE(adj.sysid == 0x3AB);
    REQUIRE(adj.site == 5);
    REQUIRE(adj.ccChannel == 0x1007);

    /* MAC_IDLE: a grant update */
    uint8_t idle[18] = { 0x7C, 0x42, 0x20, 0x07, 0x01, 0x2C,
                         0x20, 0x07, 0x01, 0x2C, 0 };
    REQUIRE(p25p2_parseMac(idle, 18, &m));
    REQUIRE(m.pdu == P25P2_MAC_IDLE);
    REQUIRE(!m.user);
    REQUIRE(m.nTsbk == 1);
    p25Tsbk upd;
    REQUIRE(p25Trunk_parseTsbk(m.tsbk[0], &upd));
    REQUIRE(upd.nGrants == 1);
    REQUIRE(upd.grant[0].channel == 0x2007);
    REQUIRE(upd.grant[0].dst == 300);
}

TEST_CASE("P25 Phase 2 receiver: MAC messages through H-DQPSK", "[p25][p2]")
{
    static p25p2Rx r;
    static uint8_t mask[2160];
    P2Seen seen;
    p25p2_init(&r, onP2Event, &seen);
    p25p2_setSystem(&r, 0xBEE00, 0x1AC, 0x1A1);
    p25p2_mask(0xBEE00, 0x1AC, 0x1A1, mask);

    uint8_t ptt[18] = { 0x24, 1,    2, 3, 4,    5,    6,    7,    8,
                        9,    0x80, 0, 0, 0x00, 0x20, 0xDC, 0x00, 0x69 };
    std::mt19937 rng(9);
    std::vector<std::vector<uint8_t>> sent;
    std::vector<uint8_t> all;
    for (int i = 0; i < 200; i++)
        all.push_back(rng() & 3);
    std::vector<uint8_t> sf = p2Superframes(4, mask, sent, rng, ptt);
    all.insert(all.end(), sf.begin(), sf.end());
    Channel ch;
    ch.noise = 150;
    std::vector<int16_t> x = modulateLsm(all, ch, 8);
    for (size_t i = 0; i < x.size(); i += 1440)
        p25p2_process(&r, &x[i],
                      (unsigned)std::min<size_t>(1440, x.size() - i));

    /* 6 a superframe, the first ones missed while the slots are learnt */
    REQUIRE(seen.macs[1].size() >= 18);
    for (auto &b : seen.macs[1]) {
        REQUIRE(b.size() == P25P2_MAC_FAST);
        REQUIRE(memcmp(b.data(), ptt, sizeof(ptt)) == 0);
    }
    REQUIRE(r.macBad == 0);
}

TEST_CASE("P25 trunking: priority calls, talkgroup flags, sites",
          "[p25][trunk]")
{
    static p25Trunk t;
    memset(&t, 0, sizeof(t));
    p25Trunk_init(&t, 851012500);
    memset(tgTable, 0, sizeof(tgTable));
    tgTable[100] = P25_TG_LISTED | 2;
    tgTable[101] = P25_TG_LISTED | 5;
    tgTable[102] = P25_TG_LISTED | P25_TG_SKIP;
    tgTable[103] = P25_TG_LISTED | P25_TG_ENC;
    t.tgFlags = tgTableFlags;
    uint8_t b[12];
    p25Tsbk iden, g100, g101, g102, g103, g104;
    idenVu(b);
    REQUIRE(p25Trunk_parseTsbk(b, &iden));
    grant(b, 0x1005, 100, 5000);
    REQUIRE(p25Trunk_parseTsbk(b, &g100));
    grant(b, 0x1006, 101, 5001);
    REQUIRE(p25Trunk_parseTsbk(b, &g101));
    grant(b, 0x1007, 102, 5002);
    REQUIRE(p25Trunk_parseTsbk(b, &g102));
    grant(b, 0x1008, 103, 5003);
    REQUIRE(p25Trunk_parseTsbk(b, &g103));
    grant(b, 0x1009, 104, 5004);
    REQUIRE(p25Trunk_parseTsbk(b, &g104));

    long long now = 1000;
    p25Trunk_control(&t, &iden, 0x293, true, false, now);
    /* Skipped; listed only */
    REQUIRE(p25Trunk_control(&t, &g102, 0x293, true, false, now)
            == P25_TRUNK_STAY);
    REQUIRE(p25Trunk_control(&t, &g104, 0x293, true, false, now)
            == P25_TRUNK_FOLLOW);
    p25Trunk_leave(&t, now);
    t.skipOn = false;
    t.listedOnly = true;
    REQUIRE(p25Trunk_control(&t, &g104, 0x293, true, false, now)
            == P25_TRUNK_STAY);
    /* Known encrypted: hidden by the settings */
    REQUIRE(p25Trunk_control(&t, &g103, 0x293, true, true, now)
            == P25_TRUNK_STAY);
    t.skipOn = false;

    /* On TG 100 (priority 2): a grant to TG 101 (5) heard there moves */
    REQUIRE(p25Trunk_control(&t, &g100, 0x293, true, false, now)
            == P25_TRUNK_FOLLOW);
    REQUIRE(p25Trunk_voiceChannel(&t, &g100, false, now) == P25_TRUNK_STAY);
    REQUIRE(p25Trunk_voiceChannel(&t, &g101, false, now) == P25_TRUNK_FOLLOW);
    REQUIRE(t.call.dst == 101);
    REQUIRE(t.preempted);
    REQUIRE(p25Trunk_target(&t) == 851006250 + 6 * 6250);
    /* Not back down to a lower one */
    REQUIRE(p25Trunk_voiceChannel(&t, &g100, false, now) == P25_TRUNK_STAY);
    REQUIRE(t.call.dst == 101);

    /* Neighbour sites and other control channels, for roaming */
    p25Trunk_leave(&t, now);
    uint8_t blk[12];
    tsbkStart(blk, P25_TSBK_ADJ_STS_BCST);
    putField(blk, 56, 12, 0x3AB);
    putField(blk, 48, 8, 1);
    putField(blk, 40, 8, 6);
    putField(blk, 24, 16, 0x1010);
    p25Tsbk adj;
    REQUIRE(p25Trunk_parseTsbk(blk, &adj));
    p25Trunk_control(&t, &adj, 0x293, true, false, now + 10);
    tsbkStart(blk, P25_TSBK_SCCB);
    putField(blk, 72, 8, 1);
    putField(blk, 64, 8, 7);
    putField(blk, 48, 16, 0x1011);
    putField(blk, 24, 16, 0x1001); /* The one listened to: left out */
    p25Tsbk sccb;
    REQUIRE(p25Trunk_parseTsbk(blk, &sccb));
    p25Trunk_control(&t, &sccb, 0x293, true, false, now + 20);
    uint32_t hz[8];
    unsigned n = p25Trunk_sites(&t, hz, 8);
    REQUIRE(n == 2);
    REQUIRE(hz[0] == 851006250 + 0x11 * 6250); /* This site's first */
    REQUIRE(hz[1] == 851006250 + 0x10 * 6250);

    /* Moving to another control channel keeps what was learnt */
    p25Trunk_moveCc(&t, hz[1]);
    REQUIRE(t.ccHz == hz[1]);
    REQUIRE(t.band[1].valid);
    REQUIRE(t.nSites == 3);
    REQUIRE(t.listedOnly);
    REQUIRE(t.tgFlags != nullptr);
    n = p25Trunk_sites(&t, hz, 8);
    REQUIRE(n == 2);
}

TEST_CASE("P25 receive filter table is the designed filter", "[p25][demod]")
{
    /*
     * The design (P25Demod.c): the inverse of the transmitter's shaping,
     * sin(x) / x, to the raised cosine's edge at 2880 Hz, a cosine taper
     * to 4 kHz, sampled every 5 Hz, Blackman window, sum of 1
     */
    const int n = P25_DEMOD_TAPS;
    const double fs = P25_DEMOD_IN_RATE / 2.0, flat = 2880.0, stop = 4000.0;
    std::vector<double> h(n);
    double sum = 0;
    for (int i = 0; i < n; i++) {
        double t = (i - (n - 1) / 2.0) / fs, v = 0;
        for (double f = 2.5; f < stop; f += 5.0) {
            double x = M_PI * f / 4800.0, g = sin(x) / x;
            if (f > flat)
                g *= 0.5 * (1 + cos(M_PI * (f - flat) / (stop - flat)));
            v += g * cos(2 * M_PI * f * t);
        }
        double w = 0.42 - 0.5 * cos(2 * M_PI * i / (n - 1))
                 + 0.08 * cos(4 * M_PI * i / (n - 1));
        h[i] = v * w;
        sum += h[i];
    }
    const float *taps = p25Demod_filterTaps();
    for (int i = 0; i < n; i++)
        REQUIRE(std::fabs(taps[i] - h[i] / sum)
                <= 1e-7 + 1e-6 * std::fabs(h[i] / sum));
}

TEST_CASE("P25 Phase 2 speech held and given back", "[p25][p2]")
{
    static p25p2Hold h;
    h.n = 0;
    uint8_t bits[P25P2_FRAME_BITS], soft[P25P2_FRAME_BITS];
    uint8_t b2[P25P2_FRAME_BITS], s2[P25P2_FRAME_BITS];
    for (unsigned f = 0; f <= P25P2_HOLD_FRAMES; f++) {
        for (unsigned i = 0; i < P25P2_FRAME_BITS; i++) {
            bits[i] = ((i + f) % 3) == 0;
            soft[i] = (uint8_t)(i + f);
        }
        REQUIRE(p25p2_holdPut(&h, bits, soft) == (f < P25P2_HOLD_FRAMES));
    }
    for (unsigned f = 0; f < P25P2_HOLD_FRAMES; f++) {
        p25p2_holdGet(&h, f, b2, s2);
        for (unsigned i = 0; i < P25P2_FRAME_BITS; i++) {
            REQUIRE(b2[i] == (((i + f) % 3) == 0));
            REQUIRE(s2[i] == (uint8_t)(i + f));
        }
    }
}
