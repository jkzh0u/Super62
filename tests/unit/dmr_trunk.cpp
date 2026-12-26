/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* DMR Tier III (protocols/DMR/DmrTrunk.h) with hand-built blocks. All
 * identities and frequencies are made up. */

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstring>
#include "protocols/DMR/DmrFec.h"
#include "protocols/DMR/DmrLink.h"
#include "protocols/DMR/DmrTrunk.h"

namespace {

constexpr uint32_t CC = 451000000;
constexpr uint32_t TC = 451012500;
constexpr uint32_t TG = 1001;
constexpr uint32_t RADIO = 2002;

struct Block {
    uint8_t b[12] = {};

    Block &put(unsigned at, unsigned n, uint32_t v)
    {
        for (unsigned i = 0; i < n; i++) {
            unsigned bit = at + i;
            if ((v >> (n - 1 - i)) & 1)
                b[bit / 8] |= (uint8_t)(0x80 >> (bit % 8));
        }
        return *this;
    }

    Block &seal(uint16_t mask)
    {
        uint16_t crc = dmrFec_crcCcitt(b, 10) ^ mask;
        b[10] = (uint8_t)(crc >> 8);
        b[11] = (uint8_t)crc;
        return *this;
    }
};

/* A CSBK's first 16 bits: last block, opcode, feature set */
Block head(uint8_t opcode, uint8_t fid = 0, bool last = true)
{
    Block x;
    x.put(0, 1, last).put(2, 6, opcode).put(8, 8, fid);
    return x;
}

Block grantBits(uint8_t op, uint16_t lcn, unsigned slot, uint32_t dst,
                uint32_t src, uint8_t fid = 0, bool last = true)
{
    Block x = head(op, fid, last);
    x.put(16, 12, lcn).put(28, 1, slot - 1).put(32, 24, dst).put(56, 24, src);
    return x;
}

Block grant(uint16_t lcn, unsigned slot = 1, uint32_t dst = TG,
            uint8_t op = 0x31, uint8_t fid = 0)
{
    return grantBits(op, lcn, slot, dst, RADIO, fid).seal(0xa5a5);
}

Block aloha()
{
    return head(0x19).seal(0xa5a5);
}

/* Absolute parameters: colour code, channel, downlink MHz and 125 Hz steps */
Block absolute(uint8_t opcode, uint8_t cc, uint16_t lcn, uint32_t hz)
{
    Block x = head(opcode);
    x.put(12, 4, cc).put(22, 12, lcn);
    /* The uplink, 5 MHz up */
    x.put(34, 10, hz / 1000000 + 5).put(44, 13, (hz % 1000000) / 125);
    x.put(57, 10, hz / 1000000).put(67, 13, (hz % 1000000) / 125);
    return x.seal(0);
}

Block clear(bool group, uint32_t dst)
{
    Block x = head(0x2e);
    x.put(31, 1, group).put(32, 24, dst).put(56, 24, RADIO);
    return x.seal(0xa5a5);
}

/* A follower on a control channel, one traffic channel listed as LCN 5 */
struct Follower {
    struct dmrTrunk t;
    long long now = 1000;

    Follower()
    {
        dmrTrunk_clear(&t);
        dmrTrunk_init(&t, CC);
        dmrTrunk_addChannel(&t, CC, 0, true);
        dmrTrunk_addChannel(&t, TC, 5, false);
    }

    enum dmrTrunkAction csbk(const Block &b, unsigned slot = 1,
                             uint32_t hold = 0)
    {
        struct dmrTrunkMsg m;
        if (!dmrTrunk_burst(&t, (uint8_t)slot, DMR_DT_CSBK, b.b, now, &m))
            return DMR_TRUNK_STAY;
        return dmrTrunk_message(&t, &m, (uint8_t)slot, hold, now);
    }

    enum dmrTrunkAction mbc(const Block &h, const Block &c, long long gap = 60)
    {
        struct dmrTrunkMsg m;
        REQUIRE_FALSE(dmrTrunk_burst(&t, 1, DMR_DT_MBC_HEADER, h.b, now, &m));
        now += gap;
        if (!dmrTrunk_burst(&t, 1, DMR_DT_MBC_CONTINUATION, c.b, now, &m))
            return DMR_TRUNK_STAY;
        return dmrTrunk_message(&t, &m, 1, 0, now);
    }
};

} // namespace

TEST_CASE("Tier III blocks are decoded and checked", "[dmr][trunk]")
{
    struct dmrTrunkMsg m;

    REQUIRE(dmrTrunk_parseCsbk(grant(5, 2).b, &m));
    CHECK(m.type == DMR_TRUNK_MSG_GRANT);
    CHECK(m.lcn == 5);
    CHECK(m.slot == 2);
    CHECK(m.group);
    CHECK(m.dst == TG);
    CHECK(m.src == RADIO);
    CHECK(m.hz == 0);

    REQUIRE(dmrTrunk_parseCsbk(grant(4094, 1, 77, 0x30).b, &m));
    CHECK_FALSE(m.group);
    CHECK(m.lcn == 4094);
    REQUIRE(dmrTrunk_parseCsbk(grant(7, 1, TG, 0x32).b, &m));
    CHECK(m.group);
    REQUIRE(dmrTrunk_parseCsbk(aloha().b, &m));
    CHECK(m.type == DMR_TRUNK_MSG_ALOHA);
    REQUIRE(dmrTrunk_parseCsbk(head(0x28).seal(0xa5a5).b, &m));
    CHECK(m.type == DMR_TRUNK_MSG_BCAST);

    /* A bad CRC, the wrong mask, a manufacturer's, protected, data */
    Block bad = grant(5);
    bad.b[11] ^= 1;
    CHECK_FALSE(dmrTrunk_parseCsbk(bad.b, &m));
    CHECK_FALSE(dmrTrunk_parseCsbk(
        grantBits(0x31, 5, 1, TG, RADIO).seal(0xaaaa).b, &m));
    CHECK_FALSE(dmrTrunk_parseCsbk(grant(5, 1, TG, 0x31, 0x10).b, &m));
    Block prot = grantBits(0x31, 5, 1, TG, RADIO);
    prot.put(1, 1, 1).seal(0xa5a5);
    CHECK_FALSE(dmrTrunk_parseCsbk(prot.b, &m));
    CHECK_FALSE(dmrTrunk_parseCsbk(grant(5, 1, TG, 0x34).b, &m));
    /* A lone block on the absolute escape, or on no channel */
    CHECK_FALSE(dmrTrunk_parseCsbk(grant(0xfff).b, &m));
    CHECK_FALSE(dmrTrunk_parseCsbk(grant(0).b, &m));
}

TEST_CASE("Tier III absolute parameters", "[dmr][trunk]")
{
    struct dmrTrunkMsg m;
    Block h = grantBits(0x31, 0xfff, 2, TG, RADIO, 0, false).seal(0xaaaa);
    Block c = absolute(0x31, 9, 300, 452037500);

    REQUIRE(dmrTrunk_parseMbc(h.b, c.b, &m));
    CHECK(m.type == DMR_TRUNK_MSG_GRANT);
    CHECK(m.hz == 452037500);
    CHECK(m.lcn == 300);
    CHECK(m.cc == 9);
    CHECK(m.slot == 2);

    Block badC = c;
    badC.b[5] ^= 4;
    CHECK_FALSE(dmrTrunk_parseMbc(h.b, badC.b, &m));
    Block badH = h;
    badH.b[10] ^= 1;
    CHECK_FALSE(dmrTrunk_parseMbc(badH.b, c.b, &m));
    /* Another opcode's continuation; a logical channel in an MBC */
    CHECK_FALSE(
        dmrTrunk_parseMbc(h.b, absolute(0x30, 9, 300, 452037500).b, &m));
    CHECK_FALSE(dmrTrunk_parseMbc(
        grantBits(0x31, 5, 1, TG, RADIO, 0, false).seal(0xaaaa).b, c.b, &m));
    /* Out of the standard's range */
    CHECK_FALSE(dmrTrunk_parseMbc(h.b, absolute(0x31, 9, 3, 12000000).b, &m));

    /* C_BCAST Chan_Freq */
    Block bh = head(0x28, 0, false);
    bh.put(16, 5, 5).put(68, 12, 41).seal(0xaaaa);
    REQUIRE(dmrTrunk_parseMbc(bh.b, absolute(0x28, 0, 41, 453000000).b, &m));
    CHECK(m.type == DMR_TRUNK_MSG_CHAN_FREQ);
    CHECK(m.lcn == 41);
    CHECK(m.hz == 453000000);
    CHECK_FALSE(
        dmrTrunk_parseMbc(bh.b, absolute(0x28, 0, 42, 453000000).b, &m));
}

TEST_CASE("Tier III grants are followed on a control channel only",
          "[dmr][trunk]")
{
    struct dmrTrunk t;
    struct dmrTrunkMsg m;
    dmrTrunk_clear(&t);
    dmrTrunk_init(&t, CC);
    dmrTrunk_addChannel(&t, TC, 5, false);
    REQUIRE(dmrTrunk_parseCsbk(grant(5).b, &m));
    CHECK(dmrTrunk_message(&t, &m, 1, 0, 100) == DMR_TRUNK_STAY);

    struct dmrTrunkMsg a;
    REQUIRE(dmrTrunk_parseCsbk(aloha().b, &a));
    CHECK(dmrTrunk_message(&t, &a, 1, 0, 100) == DMR_TRUNK_STAY);
    CHECK(dmrTrunk_message(&t, &m, 1, 0, 200) == DMR_TRUNK_FOLLOW);
    CHECK(dmrTrunk_target(&t) == TC);
}

TEST_CASE("Tier III follow and return", "[dmr][trunk]")
{
    Follower f;

    f.csbk(aloha());
    REQUIRE(f.csbk(grant(5, 2)) == DMR_TRUNK_FOLLOW);
    CHECK(f.t.away);
    CHECK(f.t.slot == 2);
    CHECK(dmrTrunk_target(&f.t) == TC);

    SECTION("nothing there")
    {
        CHECK(dmrTrunk_tick(&f.t, 0, f.now + 3000) == DMR_TRUNK_STAY);
        f.now += 3001;
        CHECK(dmrTrunk_tick(&f.t, 0, f.now) == DMR_TRUNK_RETURN);
        CHECK(dmrTrunk_target(&f.t) == CC);
        /* The same grant again, at once and later */
        CHECK(f.csbk(grant(5, 2)) == DMR_TRUNK_STAY);
        f.now += DMR_TRUNK_EMPTY_MS;
        CHECK(f.csbk(grant(5, 2)) == DMR_TRUNK_FOLLOW);
    }

    SECTION("voice, then silence")
    {
        for (int i = 0; i < 100; i++) {
            f.now += 60;
            CHECK(dmrTrunk_voice(&f.t, 2, true, f.now) == DMR_TRUNK_STAY);
            /* The other timeslot is not ours, even encrypted */
            CHECK(dmrTrunk_voice(&f.t, 1, false, f.now) == DMR_TRUNK_STAY);
            CHECK(dmrTrunk_tick(&f.t, 0, f.now) == DMR_TRUNK_STAY);
        }
        CHECK(dmrTrunk_tick(&f.t, 0, f.now + 3000) == DMR_TRUNK_STAY);
        CHECK(dmrTrunk_tick(&f.t, 0, f.now + 3001) == DMR_TRUNK_RETURN);
    }

    SECTION("cleared")
    {
        CHECK(f.csbk(clear(true, TG + 1), 2) == DMR_TRUNK_STAY);
        CHECK(f.csbk(clear(true, TG), 1) == DMR_TRUNK_STAY);
        CHECK(f.csbk(clear(true, TG), 2) == DMR_TRUNK_RETURN);
        CHECK_FALSE(f.t.away);
    }

    SECTION("cleared for all")
    {
        CHECK(f.csbk(clear(false, 0xfffed4), 2) == DMR_TRUNK_RETURN);
    }

    SECTION("encrypted: left, and not followed again while it goes on")
    {
        CHECK(dmrTrunk_voice(&f.t, 2, false, f.now) == DMR_TRUNK_RETURN);
        for (int i = 0; i < 10; i++) {
            f.now += DMR_TRUNK_SKIP_MS - 1;
            f.csbk(aloha());
            CHECK(f.csbk(grant(5, 2)) == DMR_TRUNK_STAY);
        }
        /* Another talkgroup is */
        CHECK(f.csbk(grant(5, 1, TG + 1)) == DMR_TRUNK_FOLLOW);
    }

    SECTION("red key")
    {
        CHECK(dmrTrunk_leave(&f.t, f.now) == DMR_TRUNK_RETURN);
        CHECK(f.csbk(grant(5, 2)) == DMR_TRUNK_STAY);
    }

    SECTION("the channel goes to another call")
    {
        CHECK(dmrTrunk_call(&f.t, 2, true, TG, f.now) == DMR_TRUNK_STAY);
        CHECK(dmrTrunk_call(&f.t, 1, true, 9, f.now) == DMR_TRUNK_STAY);
        CHECK(dmrTrunk_call(&f.t, 2, true, 9, f.now) == DMR_TRUNK_RETURN);
    }

    SECTION("another talkgroup held")
    {
        CHECK(dmrTrunk_tick(&f.t, TG, f.now) == DMR_TRUNK_STAY);
        CHECK(dmrTrunk_tick(&f.t, TG + 1, f.now) == DMR_TRUNK_RETURN);
    }

    SECTION("grants heard while away change nothing")
    {
        CHECK(f.csbk(grant(5, 1, TG + 1)) == DMR_TRUNK_STAY);
        CHECK(f.t.dst == TG);
    }
}

TEST_CASE("Tier III hold, private calls", "[dmr][trunk]")
{
    Follower f;
    f.csbk(aloha());
    CHECK(f.csbk(grant(5), 1, TG + 1) == DMR_TRUNK_STAY);
    CHECK(f.csbk(grant(5, 1, TG, 0x30), 1, TG) == DMR_TRUNK_STAY);
    REQUIRE(f.csbk(grant(5, 1, 77, 0x30)) == DMR_TRUNK_FOLLOW);
    /* The parties take turns */
    CHECK(dmrTrunk_call(&f.t, 1, false, RADIO, f.now) == DMR_TRUNK_STAY);
    CHECK(dmrTrunk_call(&f.t, 1, false, 77, f.now) == DMR_TRUNK_STAY);
    CHECK(f.csbk(clear(false, RADIO)) == DMR_TRUNK_RETURN);
}

TEST_CASE("Tier III grants without and with absolute parameters",
          "[dmr][trunk]")
{
    Follower f;
    f.csbk(aloha());

    /* Channel 300 is not listed: nothing to tune to */
    CHECK(f.csbk(grant(300)) == DMR_TRUNK_STAY);
    CHECK(f.t.unknownLcn == 300);

    Block h = grantBits(0x31, 0xfff, 1, TG, RADIO, 0, false).seal(0xaaaa);
    Block c = absolute(0x31, 4, 300, 452500000);
    /* A continuation too late is not the header's */
    CHECK(f.mbc(h, c, DMR_TRUNK_MBC_MS + 1) == DMR_TRUNK_STAY);
    REQUIRE(f.mbc(h, c) == DMR_TRUNK_FOLLOW);
    CHECK(dmrTrunk_target(&f.t) == 452500000);
    CHECK(f.t.cc == 4);

    /* And it has said where channel 300 is */
    CHECK(dmrTrunk_leave(&f.t, f.now) == DMR_TRUNK_RETURN);
    CHECK(f.csbk(grant(300, 1, TG + 1)) == DMR_TRUNK_FOLLOW);
    CHECK(dmrTrunk_target(&f.t) == 452500000);
}

TEST_CASE("Tier III channel numbers are per site", "[dmr][trunk]")
{
    struct dmrTrunk t;
    dmrTrunk_clear(&t);
    dmrTrunk_init(&t, 461000000);
    dmrTrunk_addChannel(&t, CC, 0, true);
    dmrTrunk_addChannel(&t, TC, 5, false);
    dmrTrunk_addChannel(&t, 461000000, 0, true);
    dmrTrunk_addChannel(&t, 461012500, 5, false);
    CHECK(dmrTrunk_lcnHz(&t, 5) == 461012500);
    /* Unlisted control channel: the sites disagree, so unknown */
    dmrTrunk_init(&t, 470000000);
    dmrTrunk_addChannel(&t, CC, 0, true);
    dmrTrunk_addChannel(&t, TC, 5, false);
    dmrTrunk_addChannel(&t, 461000000, 0, true);
    dmrTrunk_addChannel(&t, 461012500, 5, false);
    CHECK(dmrTrunk_lcnHz(&t, 5) == 0);
}

TEST_CASE("Tier III: never transmit on a trunked system", "[dmr][trunk]")
{
    Follower f;

    CHECK(dmrTrunk_txRefused(&f.t, CC)); /* listed */
    CHECK(dmrTrunk_txRefused(&f.t, TC));
    CHECK_FALSE(dmrTrunk_txRefused(&f.t, 446000000));

    /* Heard, unlisted: refused there, and after retuning */
    dmrTrunk_init(&f.t, 446000000);
    CHECK_FALSE(dmrTrunk_txRefused(&f.t, 446000000));
    f.csbk(aloha());
    CHECK(dmrTrunk_txRefused(&f.t, 446000000));
    dmrTrunk_init(&f.t, 447000000);
    CHECK(dmrTrunk_txRefused(&f.t, 446000000));
    CHECK_FALSE(dmrTrunk_txRefused(&f.t, 447000000));
}
