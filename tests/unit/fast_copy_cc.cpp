/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Fast copy of a DMR radio: its colour code voted from the bursts
 * (core/fast_copy_cc.h), with calls from the C62's own transmitter code
 * (DmrTx, DmrMod) through the receiver's demodulator, as the AnyTone's
 * would come: joined late (no header), either discriminator polarity,
 * noise. And the settings kept on green.
 */

#define CONFIG_DMR_RX

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>
#include "core/fast_copy_cc.h"
#include "core/fast_copy_ids.h"
#include "protocols/DMR/DmrMod.h"
#include "protocols/DMR/DmrStatus.h"
#include "protocols/DMR/DmrTx.h"

namespace
{

/* A simplex call's discriminator output: optional header, then voice
 * superframes from burst `first` on (late entry), a burst every 60 ms */
std::vector<int16_t> simplexCall(uint8_t cc, bool header, unsigned first,
                                 unsigned superframes, bool invert,
                                 double noise, unsigned seed)
{
    struct dmrTxCall call = { true, 37270, 37272, false, false };
    struct dmrMod mod;
    dmrMod_init(&mod, 6000.0f);
    std::mt19937 rng(seed);
    std::normal_distribution<double> g(0, 1);
    std::vector<int16_t> s;
    int16_t per[DMR_MOD_PERIOD_SAMPLES];
    uint8_t b[DMR_BURST_BITS], speech[216];

    /* Noise first, as before the receiver hears the call */
    for (int i = 0; i < 4800; i++)
        s.push_back(0);
    if (header) {
        for (int i = 0; i < 3; i++) {
            dmrTx_lcBurst(b, cc, DMR_DT_VOICE_LC_HEADER, &call);
            dmrMod_period(&mod, b, per);
            s.insert(s.end(), per, per + DMR_MOD_PERIOD_SAMPLES);
        }
    }
    for (unsigned f = 0; f < superframes; f++) {
        for (unsigned n = (f == 0) ? first : 0; n < 6; n++) {
            for (auto &x : speech)
                x = rng() & 1;
            dmrTx_voiceBurst(b, cc, n, &call, speech);
            dmrMod_period(&mod, b, per);
            s.insert(s.end(), per, per + DMR_MOD_PERIOD_SAMPLES);
        }
    }
    for (auto &x : s) {
        double v = (invert ? -x : x) + noise * g(rng);
        x = (int16_t)std::max(-32000.0, std::min(32000.0, v));
    }
    return s;
}

/* The receiver as OpMode_DMR wires it with fast copy: each burst to the
 * colour code reader, then to the link layer */
struct Rx {
    struct dmrLink link;
    struct fcCc cc;
    std::vector<dmrEvent> events;

    static void burst(void *u, const struct dmrBurst *b)
    {
        Rx *rx = static_cast<Rx *>(u);
        fcCc_burst(&rx->cc, b);
        dmrLink_burst(&rx->link, b);
    }

    Rx(bool inverted = false)
    {
        dmrLink_init(
            &link,
            [](void *u, const dmrEvent *ev) {
                static_cast<Rx *>(u)->events.push_back(*ev);
            },
            this);
        link.demod.onBurst = burst;
        link.demod.user = this;
        dmrDemod_setInverted(&link.demod, inverted);
        fcCc_reset(&cc);
    }

    /* In blocks, as the radio delivers them; the polarity flipped as
     * OpMode_DMR does once the votes say so */
    void run(const std::vector<int16_t> &s, bool flip = true)
    {
        for (size_t i = 0; i < s.size(); i += 1440) {
            dmrLink_process(&link, &s[i],
                            (unsigned)std::min<size_t>(1440, s.size() - i));
            struct fcCcResult r;
            fcCc_result(&cc, &r);
            if (flip && r.confirmed && r.flipped) {
                dmrDemod_setInverted(&link.demod, !link.demod.inverted);
                dmrLink_reset(&link);
                fcCc_flipped(&cc);
            }
        }
    }

    fcCcResult result() const
    {
        struct fcCcResult r;
        fcCc_result(&cc, &r);
        return r;
    }

    /* The colour code the link layer reported last, -1 if none (what the
     * status, and fast copy before, took) */
    int lastLinkCc() const
    {
        int c = -1;
        for (const auto &e : events) {
            if (e.type == DMR_EV_DATA)
                c = e.u.data.colourCode;
            if (e.type == DMR_EV_CALL)
                c = e.u.call.call.colourCode;
        }
        return c;
    }

    bool callNamed() const
    {
        for (const auto &e : events)
            if (e.type == DMR_EV_CALL && e.u.call.call.ids
                && e.u.call.call.dst == 37270 && e.u.call.call.src == 37272)
                return true;
        return false;
    }
};

} // namespace

TEST_CASE("Fast copy CC: every colour code, joined late", "[fastcopy][cc]")
{
    for (uint8_t cc = 0; cc < 16; cc++) {
        for (unsigned first : { 0u, 2u, 5u }) {
            Rx rx;
            rx.run(simplexCall(cc, false, first, 3, false, 300, cc + 1));
            fcCcResult r = rx.result();
            INFO("cc " << (int)cc << " first burst " << first);
            REQUIRE(r.confirmed);
            REQUIRE(r.cc == cc);
            REQUIRE_FALSE(r.flipped);
            /* Voice bits read as a slot type can pass now and then */
            REQUIRE(r.others <= 1);
        }
    }
}

TEST_CASE("Fast copy CC: from the header's slot types", "[fastcopy][cc]")
{
    for (uint8_t cc = 0; cc < 16; cc++) {
        Rx rx;
        /* The header and one superframe: three slot types, five EMBs */
        rx.run(simplexCall(cc, true, 0, 1, false, 300, 40 + cc));
        fcCcResult r = rx.result();
        INFO("cc " << (int)cc);
        REQUIRE(r.confirmed);
        REQUIRE(r.cc == cc);
    }
}

TEST_CASE("Fast copy CC: the discriminator's polarity the other way",
          "[fastcopy][cc]")
{
    for (uint8_t cc = 0; cc < 16; cc++) {
        auto s = simplexCall(cc, false, 1, 6, true, 300, 70 + cc);

        /* The link layer alone (as before): never learns the polarity
         * without a data burst, and its colour code, if any, is from
         * voice bits read as a slot type */
        Rx before;
        before.run(s, false);
        INFO("cc " << (int)cc << ", link layer alone: "
                   << before.lastLinkCc());
        REQUIRE_FALSE(dmrLink_inverted(&before.link));
        REQUIRE_FALSE(before.callNamed());

        /* With the votes: the colour code right, the polarity flipped,
         * then the call itself decoded */
        Rx rx;
        rx.run(s);
        fcCcResult r = rx.result();
        REQUIRE(r.confirmed);
        REQUIRE(r.cc == cc);
        REQUIRE_FALSE(r.flipped); /* After the flip, the votes followed */
        REQUIRE(dmrLink_inverted(&rx.link));
        REQUIRE(rx.callNamed());
    }
}

TEST_CASE("Fast copy CC: noise alone never confirms", "[fastcopy][cc]")
{
    std::mt19937 rng(5);
    std::normal_distribution<double> g(0, 1);
    for (double level : { 2000.0, 6000.0 }) {
        std::vector<int16_t> s(48000 * 20);
        for (auto &x : s)
            x = (int16_t)(level * g(rng));
        Rx rx;
        rx.run(s);
        fcCcResult r = rx.result();
        INFO("noise " << level << ": " << (int)r.votes << " votes");
        REQUIRE_FALSE(r.confirmed);
    }
}

/* A burst made by hand: an EMB or a slot type, with bits flipped */
static struct dmrBurst handBurst(bool sync, bool voice, uint32_t index)
{
    struct dmrBurst b;
    memset(&b, 0, sizeof(b));
    b.sync = sync ? DMR_SYNC_MS : DMR_SYNC_NONE;
    b.voice = voice;
    b.index = index;
    return b;
}

static void putBits(struct dmrBurst *b, unsigned at, uint32_t v, unsigned n)
{
    for (unsigned i = 0; i < n; i++)
        b->bits[at + i] = (v >> (n - 1 - i)) & 1;
}

static struct dmrBurst embBurst(uint8_t cc, unsigned pos, uint32_t index,
                                uint16_t errors)
{
    static const uint8_t lcss[6] = { 0, 1, 3, 3, 2, 0 };
    struct dmrBurst b = handBurst(false, false, index);
    uint16_t emb = dmrFec_qr1676Encode((uint8_t)(cc << 3 | lcss[pos]));
    emb ^= errors;
    putBits(&b, FCCC_EMB1, emb >> 8, 8);
    putBits(&b, FCCC_EMB2, emb & 0xff, 8);
    return b;
}

TEST_CASE("Fast copy CC: only fields with one error at most vote",
          "[fastcopy][cc]")
{
    struct fcCc c;
    fcCc_reset(&c);
    struct dmrBurst a = handBurst(true, true, 0);
    /* One error in each EMB: votes */
    fcCc_burst(&c, &a);
    for (unsigned pos = 1; pos <= 5; pos++) {
        struct dmrBurst b = embBurst(7, pos, pos, 1u << pos);
        fcCc_burst(&c, &b);
    }
    struct fcCcResult r;
    fcCc_result(&c, &r);
    REQUIRE(r.confirmed);
    REQUIRE(r.cc == 7);
    REQUIRE(r.votes == 5);

    /* Two errors (QR corrects them, possibly into another code): none */
    fcCc_reset(&c);
    fcCc_burst(&c, &a);
    for (unsigned pos = 1; pos <= 5; pos++) {
        struct dmrBurst b = embBurst(7, pos, pos, 0x0101u << (pos % 7));
        fcCc_burst(&c, &b);
    }
    fcCc_result(&c, &r);
    REQUIRE_FALSE(r.heard);

    /* An EMB out of its place (burst B's start in burst D): none */
    fcCc_reset(&c);
    fcCc_burst(&c, &a);
    struct dmrBurst b = embBurst(7, 1, 3, 0);
    fcCc_burst(&c, &b);
    fcCc_result(&c, &r);
    REQUIRE_FALSE(r.heard);

    /* A slot type with a reserved data type: none; with one error: votes */
    fcCc_reset(&c);
    struct dmrBurst d = handBurst(true, false, 0);
    uint32_t st = dmrFec_golay2087Encode((uint8_t)(9 << 4 | 14));
    putBits(&d, FCCC_SLOT_TYPE1, st >> 10, 10);
    putBits(&d, FCCC_SLOT_TYPE2, st & 0x3ff, 10);
    fcCc_burst(&c, &d);
    fcCc_result(&c, &r);
    REQUIRE_FALSE(r.heard);
    st = dmrFec_golay2087Encode((uint8_t)(9 << 4 | DMR_DT_IDLE)) ^ 0x100;
    putBits(&d, FCCC_SLOT_TYPE1, st >> 10, 10);
    putBits(&d, FCCC_SLOT_TYPE2, st & 0x3ff, 10);
    fcCc_burst(&c, &d);
    fcCc_result(&c, &r);
    REQUIRE(r.heard);
    REQUIRE(r.cc == 9);
    REQUIRE_FALSE(r.confirmed);
}

TEST_CASE("Fast copy CC: a stray vote keeps it unconfirmed",
          "[fastcopy][cc]")
{
    struct fcCc c;
    fcCc_reset(&c);
    struct dmrBurst a = handBurst(true, true, 0);
    fcCc_burst(&c, &a);
    /* Four for CC 3, two for CC 12: not three times as many */
    for (unsigned pos = 1; pos <= 4; pos++) {
        struct dmrBurst b = embBurst(3, pos, pos, 0);
        fcCc_burst(&c, &b);
    }
    a.index = 6;
    fcCc_burst(&c, &a);
    for (unsigned pos = 1; pos <= 2; pos++) {
        struct dmrBurst b = embBurst(12, pos, 6 + pos, 0);
        fcCc_burst(&c, &b);
    }
    struct fcCcResult r;
    fcCc_result(&c, &r);
    REQUIRE(r.heard);
    REQUIRE(r.cc == 3);
    REQUIRE_FALSE(r.confirmed);
    /* Two more for CC 3: confirmed */
    for (unsigned pos = 3; pos <= 4; pos++) {
        struct dmrBurst b = embBurst(3, pos, 6 + pos, 0);
        fcCc_burst(&c, &b);
    }
    fcCc_result(&c, &r);
    REQUIRE(r.confirmed);
    REQUIRE(r.cc == 3);

    /* Packed for the UI and back */
    struct fcCcResult u;
    fcCc_unpack(fcCc_pack(&r), &u);
    REQUIRE(u.heard == r.heard);
    REQUIRE(u.confirmed == r.confirmed);
    REQUIRE(u.cc == r.cc);
    REQUIRE(u.votes == r.votes);
    REQUIRE(u.others == r.others);
}

TEST_CASE("Fast copy CC: kept on green only once confirmed",
          "[fastcopy][cc]")
{
    for (uint8_t cc = 0; cc < 16; cc++) {
        settings_t s;
        memset(&s, 0, sizeof(s));
        s.dmrColourCode = 2; /* CC1 set before */
        s.dmrTxCc = 2;
        struct fastCopyIds ids;
        memset(&ids, 0, sizeof(ids));
        struct fcCcResult r = { true, false, cc, 3, 0, false };

        /* Heard, not confirmed: the settings stay */
        fastCopyIds_dmrVotes(&ids, &r);
        REQUIRE(ids.codeHeard);
        REQUIRE_FALSE(ids.codeKnown);
        REQUIRE_FALSE(fastCopyIds_keep(&s, OPMODE_DMR, &ids));
        REQUIRE(s.dmrColourCode == 2);
        REQUIRE(s.dmrTxCc == 2);

        /* Confirmed: received and sent with it (stored CC + 1), and what
         * the transmitter then sends is that code */
        r.confirmed = true;
        fastCopyIds_dmrVotes(&ids, &r);
        REQUIRE(fastCopyIds_keep(&s, OPMODE_DMR, &ids));
        REQUIRE(s.dmrColourCode == cc + 1);
        REQUIRE(s.dmrTxCc == cc + 1);
        REQUIRE(dmrTx_colourCode(s.dmrTxCc) == cc);
    }
}
