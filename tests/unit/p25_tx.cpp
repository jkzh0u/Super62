/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * P25 transmitter (P25Tx.h, P25Mod.h): a call built and modulated as the
 * C62 sends it (OpMode_P25.cpp), into the receiver.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <random>
#include <vector>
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
    unsigned n = p25Tx_hdu(nac, tg, 0, &crypt, buf);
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

    REQUIRE(seen.voice.size() == voice.size());
    int errs = 0;
    for (size_t i = 0; i < voice.size(); i++)
        for (size_t b = 0; b < P25_IMBE_BITS; b++)
            errs += seen.voice[i][b] != voice[i][b];
    REQUIRE(errs == 0);
    for (auto n : seen.nacs)
        REQUIRE(n == nac);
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
