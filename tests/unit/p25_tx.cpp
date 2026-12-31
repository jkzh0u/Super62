/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * P25 transmitter (P25Tx.h, P25Mod.h): a call built and modulated as the
 * C62 sends it (OpMode_P25.cpp), into the receiver.
 */

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <random>
#include <vector>
#include "protocols/P25/P25Crypt.h"
#include "protocols/P25/P25Link.h"
#include "protocols/P25/P25Mod.h"
#include "protocols/P25/P25Tx.h"

namespace
{

struct Seen {
    std::vector<p25Event> calls;
    std::vector<std::vector<uint8_t>> voice;
    std::vector<uint16_t> nacs;
};

void onEvent(void *user, const p25Event *ev)
{
    Seen *s = (Seen *)user;
    if (ev->type == P25_EV_CALL)
        s->calls.push_back(*ev);
    if (ev->type == P25_EV_VOICE) {
        s->voice.emplace_back(ev->u.voice.bits,
                              ev->u.voice.bits + P25_IMBE_BITS);
        s->nacs.push_back(ev->nac);
    }
}

/** The call as OpMode_P25.cpp sends it: HDU, superframes, TDULC */
std::vector<uint8_t> call(uint16_t nac, uint16_t tg, uint32_t src,
                          unsigned supers,
                          std::vector<std::vector<uint8_t>> &voiceOut)
{
    std::vector<uint8_t> out;
    uint8_t buf[P25_FRAME_MAX];
    p25TxCrypt crypt;
    memset(&crypt, 0, sizeof(crypt));
    crypt.algId = P25_ALG_CLEAR;
    uint8_t lc[9];
    p25Tx_lcGroup(tg, src, 0, lc);
    unsigned n = p25Tx_preamble(P25_TX_PREAMBLE_SYMBOLS, buf);
    out.insert(out.end(), buf, buf + n);
    n = p25Tx_hdu(nac, tg, 0, &crypt, buf);
    out.insert(out.end(), buf, buf + n);
    std::mt19937 rng(3);
    for (unsigned l = 0; l < 2 * supers; l++) {
        uint8_t v[P25_LDU_VOICE][P25_IMBE_BITS];
        for (unsigned j = 0; j < P25_LDU_VOICE; j++) {
            /* The first LDU silent, as when the encoder is not ready yet */
            if (l == 0)
                p25Tx_silence(v[j]);
            else
                for (auto &b : v[j])
                    b = rng() & 1;
            voiceOut.emplace_back(v[j], v[j] + P25_IMBE_BITS);
        }
        n = (l % 2 == 0) ? p25Tx_ldu1(nac, lc, v, buf) :
                           p25Tx_ldu2(nac, &crypt, v, buf);
        out.insert(out.end(), buf, buf + n);
    }
    n = p25Tx_tdulc(nac, lc, buf);
    out.insert(out.end(), buf, buf + n);
    n = p25Tx_tdu(nac, buf);
    out.insert(out.end(), buf, buf + n);
    return out;
}

/** Through the modulator, 40 ms at a time, padded as OpMode_P25.cpp does */
std::vector<int16_t> modulate(const std::vector<uint8_t> &sym, float outer)
{
    p25Mod m;
    p25Mod_init(&m, outer);
    std::vector<uint8_t> s = sym;
    /* Carrier before (as the transmitter keys up) and after */
    std::vector<uint8_t> pad(P25_MOD_PERIOD_SYMBOLS * 2);
    for (size_t k = 0; k < pad.size(); k++)
        pad[k] = (k & 1) ? 0 : 2;
    s.insert(s.begin(), pad.begin(), pad.end());
    s.insert(s.end(), pad.begin(), pad.end());
    while (s.size() % P25_MOD_PERIOD_SYMBOLS)
        s.push_back((s.size() & 1) ? 0 : 2);
    std::vector<int16_t> out(s.size() * P25_MOD_SPS);
    for (size_t p = 0; p < s.size(); p += P25_MOD_PERIOD_SYMBOLS)
        p25Mod_period(&m, &s[p], &out[p * P25_MOD_SPS]);
    return out;
}

} // namespace

TEST_CASE("P25 modulator: a sustained symbol reaches its level", "[p25][tx]")
{
    p25Mod m;
    p25Mod_init(&m, 3000.0f);
    std::vector<uint8_t> plus3(P25_MOD_PERIOD_SYMBOLS, 1);
    std::vector<uint8_t> minus1(P25_MOD_PERIOD_SYMBOLS, 2);
    int16_t out[P25_MOD_PERIOD_SAMPLES];
    p25Mod_period(&m, plus3.data(), out);
    p25Mod_period(&m, plus3.data(), out);
    REQUIRE(out[P25_MOD_PERIOD_SAMPLES / 2] >= 2990);
    REQUIRE(out[P25_MOD_PERIOD_SAMPLES / 2] <= 3010);
    p25Mod_period(&m, minus1.data(), out);
    p25Mod_period(&m, minus1.data(), out);
    REQUIRE(out[P25_MOD_PERIOD_SAMPLES / 2] >= -1003);
    REQUIRE(out[P25_MOD_PERIOD_SAMPLES / 2] <= -997);
}

TEST_CASE("P25 transmitter: a call heard by the receiver", "[p25][tx]")
{
    static p25Link l;
    Seen seen;
    p25Link_init(&l, onEvent, &seen);
    std::vector<std::vector<uint8_t>> voice;
    const uint16_t nac = 0x293, tg = 37270;
    const uint32_t src = 37272;
    std::vector<int16_t> x = modulate(call(nac, tg, src, 3, voice), 2500.0f);
    for (size_t i = 0; i < x.size(); i += 1440)
        p25Link_process(&l, &x[i],
                        (unsigned)std::min<size_t>(1440, x.size() - i));

    REQUIRE(seen.calls.size() >= 2);
    const p25Event &first = seen.calls.front();
    REQUIRE(first.u.call.what == P25_CALL_START);
    REQUIRE(first.u.call.call.dst == tg);
    REQUIRE(first.nac == nac);
    const p25Event &last = seen.calls.back();
    REQUIRE(last.u.call.what == P25_CALL_END);
    REQUIRE(last.u.call.call.ids);
    REQUIRE(last.u.call.call.group);
    REQUIRE(last.u.call.call.src == src);
    REQUIRE(last.u.call.call.dst == tg);
    REQUIRE_FALSE(last.u.call.call.encrypted);
    /* The TDU after the TDULC: no second end, no new call */
    unsigned starts = 0, ends = 0;
    for (const p25Event &e : seen.calls) {
        starts += e.u.call.what == P25_CALL_START;
        ends += e.u.call.what == P25_CALL_END;
    }
    REQUIRE(starts == 1);
    REQUIRE(ends == 1);

    REQUIRE(seen.voice.size() == voice.size());
    int errs = 0;
    for (size_t i = 0; i < voice.size(); i++)
        for (size_t b = 0; b < P25_IMBE_BITS; b++)
            errs += seen.voice[i][b] != voice[i][b];
    REQUIRE(errs == 0);
    for (auto n : seen.nacs)
        REQUIRE(n == nac);
}

namespace
{

/** A speech frame that carries its number in its first 16 bits */
void numbered(unsigned k, uint8_t bits[P25_IMBE_BITS])
{
    std::mt19937 rng(k);
    for (unsigned i = 0; i < P25_IMBE_BITS; i++)
        bits[i] = rng() & 1;
    for (unsigned i = 0; i < 16; i++)
        bits[i] = ((k + 1) >> (15 - i)) & 1;
}

/** @return the frame's number, -1 for silence */
int numberOf(const uint8_t bits[P25_IMBE_BITS])
{
    uint8_t q[P25_IMBE_BITS];
    p25Tx_silence(q);
    if (memcmp(q, bits, P25_IMBE_BITS) == 0)
        return -1;
    unsigned v = 0;
    for (unsigned i = 0; i < 16; i++)
        v = (v << 1) | bits[i];
    return (int)v - 1;
}

struct TxRun {
    std::vector<int> sent; /* Frame numbers in air order, -1 silence */
    unsigned holes;        /* Silent frames between two speech frames */
};

/**
 * A call as OpMode_P25.cpp times it: the frames built when the modulator's
 * 40 ms period needs them (preamble 384 and HDU 396 symbols, LDUs 864,
 * periods 192), speech frame f ready at offset + 20 (f + 1) ms plus up to
 * jitter ms (encoding time), in order. Old: each voice frame taken if
 * ready, else silence.
 */
TxRun simulate(bool old, int offsetMs, int jitterMs, unsigned seed,
               unsigned ldus)
{
    std::mt19937 rng(seed);
    std::vector<double> ready;
    double prev = 0;
    for (unsigned f = 0; f < 9 * ldus + 64; f++) {
        double t = offsetMs + 20.0 * (f + 1)
                 + (jitterMs ? (double)(rng() % (unsigned)(jitterMs + 1)) : 0);
        prev = std::max(prev, t);
        ready.push_back(prev);
    }
    static p25TxSpeech sp;
    p25TxSpeech_reset(&sp);
    unsigned next = 0; /* Next frame of the encoder's queue */
    unsigned built = 0, ldu = 0;
    TxRun r;
    for (unsigned p = 0; ldu < ldus; p++) {
        double now = 40.0 * p;
        while (built < 192 * (p + 1) && ldu < ldus) {
            if (built == 0) {
                built += P25_TX_PREAMBLE_SYMBOLS + P25_HDU_SYMBOLS;
                continue;
            }
            uint8_t v[P25_LDU_VOICE][P25_IMBE_BITS];
            if (old) {
                for (unsigned j = 0; j < P25_LDU_VOICE; j++) {
                    if (ready[next] <= now)
                        numbered(next++, v[j]);
                    else
                        p25Tx_silence(v[j]);
                }
            } else {
                uint8_t one[P25_IMBE_BITS];
                while (!p25TxSpeech_full(&sp) && ready[next] <= now) {
                    numbered(next++, one);
                    p25TxSpeech_push(&sp, one);
                }
                p25TxSpeech_ldu(&sp, false, v);
            }
            for (unsigned j = 0; j < P25_LDU_VOICE; j++)
                r.sent.push_back(numberOf(v[j]));
            built += P25_LDU_SYMBOLS;
            ldu++;
        }
    }
    r.holes = 0;
    int lastSpeech = -1, pending = 0;
    for (int n : r.sent) {
        if (n < 0) {
            pending++;
            continue;
        }
        if (lastSpeech >= 0)
            r.holes += pending;
        pending = 0;
        lastSpeech = n;
    }
    return r;
}

} // namespace

TEST_CASE("P25 transmit speech: short LDUs pad in front, keep a margin",
          "[p25][tx]")
{
    static p25TxSpeech s;
    p25TxSpeech_reset(&s);
    uint8_t one[P25_IMBE_BITS], v[P25_LDU_VOICE][P25_IMBE_BITS];
    for (unsigned k = 0; k < 5; k++) {
        numbered(k, one);
        p25TxSpeech_push(&s, one);
    }
    /* Five in hand: two sent at the end of the LDU, three kept */
    REQUIRE(p25TxSpeech_ldu(&s, false, v) == 2);
    for (unsigned j = 0; j < 7; j++)
        REQUIRE(numberOf(v[j]) == -1);
    REQUIRE(numberOf(v[7]) == 0);
    REQUIRE(numberOf(v[8]) == 1);
    REQUIRE(s.count == P25_TX_SPEECH_MARGIN);
    for (unsigned k = 5; k < 14; k++) {
        numbered(k, one);
        p25TxSpeech_push(&s, one);
    }
    REQUIRE(p25TxSpeech_ldu(&s, false, v) == 9);
    for (unsigned j = 0; j < 9; j++)
        REQUIRE(numberOf(v[j]) == (int)(2 + j));
    /* The end: what is left first, silence after */
    REQUIRE(p25TxSpeech_ldu(&s, true, v) == 3);
    REQUIRE(numberOf(v[0]) == 11);
    REQUIRE(numberOf(v[2]) == 13);
    REQUIRE(numberOf(v[3]) == -1);
    REQUIRE(s.shortLdus == 1);
    /* Never more than it holds */
    for (unsigned k = 0; k < P25_TX_SPEECH_MAX + 4; k++)
        p25TxSpeech_push(&s, one);
    REQUIRE(s.count == P25_TX_SPEECH_MAX);
}

TEST_CASE("P25 transmit speech: no holes in the speech with encoder jitter",
          "[p25][tx]")
{
    /* 10 s calls, every start offset of the microphone, each frame ready up
     * to 0 to 30 ms late (the C62 logs DMR's AMBE+2 encoding at up to 28 ms
     * a frame), 5 seeds each */
    for (int jitter : { 0, 10, 20, 30 }) {
        unsigned oldHoles = 0, newHoles = 0, runs = 0;
        for (int off = 0; off < 40; off++) {
            for (unsigned seed = 0; seed < 5; seed++) {
                TxRun a = simulate(true, off, jitter, 100 * off + seed, 56);
                TxRun b = simulate(false, off, jitter, 100 * off + seed, 56);
                oldHoles += a.holes;
                newHoles += b.holes;
                runs++;
                /* Every frame in order, none dropped or repeated */
                int expect = 0;
                for (int n : b.sent)
                    if (n >= 0)
                        REQUIRE(n == expect++);
                REQUIRE(expect > 9 * 50);
            }
        }
        /* 2026-12-19: old 7.5 to 8.6 a call, new 0 */
        INFO("late up to " << jitter << " ms: silent frames inside the "
             "speech per 10 s call: old " << (double)oldHoles / runs
             << ", new " << (double)newHoles / runs);
        CHECK(oldHoles > runs); /* The old way: more than one a call */
        CHECK(newHoles == 0);
    }
}

TEST_CASE("P25 transmitter: inverted, as the C62's modulator input",
          "[p25][tx]")
{
    static p25Link l;
    Seen seen;
    p25Link_init(&l, onEvent, &seen);
    std::vector<std::vector<uint8_t>> voice;
    std::vector<int16_t> x = modulate(call(0x1a1, 102, 1234567, 2, voice),
                                      -2500.0f);
    for (size_t i = 0; i < x.size(); i += 1440)
        p25Link_process(&l, &x[i],
                        (unsigned)std::min<size_t>(1440, x.size() - i));
    REQUIRE(seen.voice.size() == voice.size());
    REQUIRE(l.demod.inverted);
    REQUIRE(seen.calls.back().u.call.call.src == 1234567);
}

namespace
{

struct Mi {
    bool known;
    uint64_t mi;
    uint8_t index, algId;
    uint16_t keyId;
};

void onMi(void *user, const p25Event *ev)
{
    if (ev->type == P25_EV_VOICE)
        static_cast<std::vector<Mi> *>(user)->push_back(
            { ev->u.voice.miKnown, ev->u.voice.mi, ev->u.voice.index,
              ev->u.voice.algId, ev->u.voice.keyId });
}

}

TEST_CASE("P25 AES-256: the receiver follows the MI", "[p25][tx][crypt]")
{
    static p25Link l;
    std::vector<Mi> seen;
    p25Link_init(&l, onMi, &seen);

    const uint64_t mi0 = 0x0123456789abcdefULL;
    p25TxCrypt crypt;
    memset(&crypt, 0, sizeof(crypt));
    crypt.algId = P25_ALG_AES256;
    crypt.keyId = 7;
    auto setMi = [&crypt](uint64_t mi) {
        for (int i = 0; i < 8; i++)
            crypt.mi[i] = (uint8_t)(mi >> (56 - 8 * i));
    };

    /* As OpMode_P25.cpp: the HDU has the first superframe's MI, each LDU2
     * the next one's */
    std::vector<uint8_t> out;
    uint8_t buf[P25_FRAME_MAX], lc[9];
    uint8_t v[P25_LDU_VOICE][P25_IMBE_BITS];
    for (auto &f : v)
        p25Tx_silence(f);
    p25Tx_lcGroup(100, 200, 0, lc);
    auto add = [&out, &buf](unsigned n) {
        out.insert(out.end(), buf, buf + n);
    };
    add(p25Tx_preamble(P25_TX_PREAMBLE_SYMBOLS, buf));
    setMi(mi0);
    add(p25Tx_hdu(0x293, 100, 0, &crypt, buf));
    uint64_t mi = mi0;
    for (int super = 0; super < 3; super++) {
        add(p25Tx_ldu1(0x293, lc, v, buf));
        mi = p25Crypt_nextMi(mi);
        setMi(mi);
        add(p25Tx_ldu2(0x293, &crypt, v, buf));
    }
    add(p25Tx_tdulc(0x293, lc, buf));
    add(p25Tx_tdu(0x293, buf));

    std::vector<int16_t> x = modulate(out, 2500.0f);
    for (size_t i = 0; i < x.size(); i += 1440)
        p25Link_process(&l, &x[i],
                        (unsigned)std::min<size_t>(1440, x.size() - i));

    REQUIRE(seen.size() == 3 * 2 * P25_LDU_VOICE);
    uint64_t want = mi0;
    for (size_t i = 0; i < seen.size(); i++) {
        REQUIRE(seen[i].known);
        REQUIRE(seen[i].mi == want);
        REQUIRE(seen[i].algId == P25_ALG_AES256);
        REQUIRE(seen[i].keyId == 7);
        REQUIRE(seen[i].index == i % (2 * P25_LDU_VOICE));
        if (i % (2 * P25_LDU_VOICE) == 2 * P25_LDU_VOICE - 1)
            want = p25Crypt_nextMi(want);
    }
}
