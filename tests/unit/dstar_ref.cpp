/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <vector>
#include "protocols/DSTAR/DstarRx.h"
#include "protocols/DSTAR/DstarVoice.h"
#include "protocols/DV/DvTx.h"

/*
 * D-STAR transmit against references other than our own receiver (which
 * would forgive a mistake it shares): bits from MMDVM's modem (DStarTX.cpp
 * txHeader()), MMDVMHost (DStarDefines.h, AMBEFEC.cpp regenerateDStar()),
 * ircDDBGateway's slow data encoder and the JARL D-STAR standard. The
 * vectors were made by running their code, outside this tree.
 */

namespace
{

/* Bytes as sent, each byte's lowest bit first (JARL Ap1.4), to bits */
std::vector<uint8_t> lsbBits(const uint8_t *b, unsigned n)
{
    std::vector<uint8_t> out;
    for (unsigned k = 0; k < n; k++)
        for (unsigned i = 0; i < 8; i++)
            out.push_back((b[k] >> i) & 1);
    return out;
}

/*
 * MMDVM's txHeader() output (83 bytes: 4 bits of the frame sync's tail,
 * then the 660 coded bits) for a header whose CRC MMDVMHost's
 * CCRC::addCCITT161() set
 */
/* DIRECT/DIRECT/CQCQCQ/N0CALL, flags 0: CRC 0x96 0xb9 */
const uint8_t mmdvmDirect[83] = {
    0x80, 0xd3, 0xbc, 0x0d, 0x04, 0xc4, 0xbf, 0x8e, 0x0a, 0x0a, 0x35, 0xca,
    0xb1, 0x0b, 0x1e, 0xeb, 0xb5, 0x50, 0xb6, 0x61, 0x1f, 0x6f, 0x90, 0x6d,
    0x73, 0xb9, 0x2a, 0x2b, 0x3c, 0xc1, 0x7c, 0x7a, 0xff, 0x35, 0x60, 0x82,
    0xa5, 0x82, 0x61, 0x89, 0x3d, 0xd0, 0x7e, 0x0f, 0x3a, 0x7e, 0xac, 0x8e,
    0xff, 0x6c, 0x79, 0xf6, 0xdd, 0xe1, 0xc8, 0xcd, 0xde, 0xf9, 0x4e, 0xe8,
    0x02, 0xbd, 0x1a, 0xb5, 0xea, 0xe7, 0xb3, 0x72, 0x20, 0x39, 0x95, 0x9c,
    0x40, 0xad, 0x46, 0x48, 0xad, 0x74, 0xb7, 0xe5, 0x9a, 0xe4, 0x9b,
};
/* VE3RPT G/VE3RPT B/CQCQCQ/VA3ABC/ID51, flag 1 0x40: CRC 0xa4 0x23 */
const uint8_t mmdvmRepeater[83] = {
    0x80, 0x99, 0x3c, 0x1c, 0xac, 0xc0, 0x87, 0x47, 0x20, 0x0b, 0x57, 0x56,
    0xa7, 0x23, 0x52, 0xf8, 0x34, 0xa0, 0x16, 0x66, 0x1f, 0x24, 0xd0, 0x2c,
    0xa3, 0x2d, 0x3d, 0x27, 0xf0, 0x89, 0xfc, 0x80, 0x73, 0x30, 0xcc, 0x45,
    0xfc, 0x83, 0xd9, 0x09, 0x2e, 0xf4, 0xa3, 0x66, 0x7a, 0xd4, 0xa2, 0x84,
    0x3d, 0x6b, 0x7b, 0x76, 0xcf, 0xb1, 0xca, 0x7d, 0x0f, 0xe8, 0xc2, 0x62,
    0x8c, 0xdd, 0x0b, 0x57, 0xea, 0x2a, 0x02, 0x72, 0x50, 0x71, 0xa9, 0x5c,
    0x20, 0x63, 0x47, 0x02, 0xec, 0x74, 0xf7, 0x61, 0x91, 0xe4, 0x8a,
};

void checkHeader(struct dstarTxCall *c, const uint8_t *ref, uint8_t crc0,
                 uint8_t crc1)
{
    std::vector<uint8_t> bits(DSTAR_TX_HEADER_BITS);
    REQUIRE(dstarTx_header(c, bits.data()) == DSTAR_TX_HEADER_BITS);
    CHECK(c->header[39] == crc0);
    CHECK(c->header[40] == crc1);

    std::vector<uint8_t> want = lsbBits(ref, 83);
    const unsigned at = DSTAR_TX_PREAMBLE_BITS + 24;
    unsigned diff = 0;
    for (unsigned i = 0; i < DSTAR_HEADER_BITS; i++)
        diff += (bits[at + i] != want[4 + i]);
    CHECK(diff == 0);
    /* The sync's tail MMDVM puts in the first byte's low nibble */
    for (unsigned i = 0; i < 4; i++)
        CHECK(bits[at - 4 + i] == want[i]);
}

/* A slow data block as sent in frames f and f + 1, descrambled */
void block(const std::vector<std::vector<uint8_t>> &frames, unsigned f,
           uint8_t out[6])
{
    for (unsigned h = 0; h < 2; h++)
        for (unsigned k = 0; k < 3; k++) {
            uint8_t v = 0;
            for (unsigned i = 0; i < 8; i++)
                v |= (uint8_t)(frames[f + h][72 + 8 * k + i] << i);
            out[3 * h + k] = v ^ dstar_scrambler[k];
        }
}

/* Golay(24,12) as MMDVMHost codes it (x^11+x^10+x^6+x^5+x^4+x^2+1, then
 * even parity): checked equal to its encode24128() for all 4096 words */
uint32_t golay24(uint32_t d)
{
    uint32_t r = d << 11;
    for (int i = 22; i >= 11; i--)
        if (r & (1u << i))
            r ^= 0xc75u << (i - 11);
    uint32_t c = (d << 11) | r;
    return (c << 1) | (__builtin_popcount(c) & 1);
}

/* The PRNG on C1, seeded from C0's data: equal to MMDVMHost's PRNG_TABLE */
uint32_t prng24(uint32_t d)
{
    uint32_t p = 16 * d, out = 0;
    for (int i = 0; i < 24; i++) {
        p = (173 * p + 13849) & 0xffff;
        out = (out << 1) | (p >> 15);
    }
    return out;
}

/*
 * Frames made by MMDVMHost's D-STAR FEC (encode24128() on a and b, b XOR
 * PRNG_TABLE[a], c plain, at DSTAR_A/B/C_TABLE): a, b and the 9 bytes
 */
struct VoiceRef {
    uint32_t a, b;
    uint8_t bytes[9];
};
const VoiceRef voiceRefs[] = {
    { 0x901, 0xd86, { 0x88, 0x85, 0xfb, 0x28, 0x47, 0x83, 0x64, 0x47, 0xe4 } },
    { 0x3b8, 0x84d, { 0x34, 0xac, 0xb3, 0xb9, 0x3e, 0xa4, 0xec, 0xd6, 0x0b } },
    { 0x61d, 0xa74, { 0x2f, 0x19, 0x93, 0x64, 0x02, 0xad, 0xcf, 0xd5, 0xaa } },
    { 0x5b3, 0xbff, { 0x13, 0x96, 0xef, 0xb4, 0xdd, 0xa0, 0x60, 0xde, 0x25 } },
    { 0xfcc, 0x01c, { 0xc6, 0xee, 0xfc, 0xd6, 0xe0, 0x88, 0xb2, 0x03, 0xcc } },
    { 0x1b6, 0xacd, { 0x08, 0x56, 0xa2, 0xa1, 0x0c, 0xa1, 0x77, 0x2b, 0xd5 } },
    { 0x9e0, 0x2f9, { 0xb4, 0xa5, 0xfd, 0x9b, 0x6a, 0x82, 0x61, 0x15, 0x5f } },
    { 0xa60, 0x487, { 0xd8, 0x08, 0x40, 0x2b, 0x9b, 0x48, 0x7c, 0xd2, 0x53 } },
    /* The AMBE silence frame of every D-STAR radio (MMDVMHost
     * DSTAR_NULL_AMBE_DATA_BYTES): regenerates with no errors */
    { 0xf85, 0x4aa, { 0x9e, 0x8d, 0x32, 0x88, 0x26, 0x1a, 0x3f, 0x61, 0xe8 } },
};

} // namespace

TEST_CASE("D-STAR header coding is MMDVM's", "[dstar][ref]")
{
    static struct dstarTxCall c;
    dstarTx_init(&c, "n0call", "", "CQCQCQ", "", "", "Super62");
    const uint8_t direct[3 + 8 + 8 + 8 + 8 + 4 + 1] =
        "\0\0\0DIRECT  DIRECT  CQCQCQ  N0CALL      ";
    CHECK(memcmp(c.header, direct, 39) == 0);
    checkHeader(&c, mmdvmDirect, 0x96, 0xb9);

    dstarTx_init(&c, "VA3ABC", "ID51", "CQCQCQ", "VE3RPT B", "VE3RPT G",
                 "");
    CHECK(c.header[0] == 0x40);
    checkHeader(&c, mmdvmRepeater, 0xa4, 0x23);
}

TEST_CASE("D-STAR sync patterns are MMDVM's", "[dstar][ref]")
{
    static struct dstarTxCall c;
    dstarTx_init(&c, "N0CALL", "", "CQCQCQ", "", "", "");
    std::vector<uint8_t> bits(DSTAR_TX_HEADER_BITS);
    dstarTx_header(&c, bits.data());

    /* MMDVM: preamble 0xAA, then 0xEA 0xA6 and the header (from a nibble
     * on); JARL: 1010..., then 111011001010000 */
    const uint8_t pre[] = { 0xaa, 0xaa, 0xaa, 0xea, 0xa6 };
    std::vector<uint8_t> want = lsbBits(pre, sizeof(pre));
    const unsigned at = DSTAR_TX_PREAMBLE_BITS + 24 - 4 - 40;
    for (unsigned i = 0; i < 40; i++)
        CHECK(bits[at + i] == want[i]);
    for (unsigned i = 0; i < DSTAR_TX_PREAMBLE_BITS; i++)
        CHECK(bits[i] == (i & 1));

    /* The data sync, MMDVMHost's 0x55 0x2D 0x16; silence as its null AMBE */
    uint8_t f[DSTAR_TX_FRAME_BITS];
    dstarTx_frame(&c, NULL, f);
    const uint8_t sync[] = { 0x9e, 0x8d, 0x32, 0x88, 0x26, 0x1a, 0x3f, 0x61,
                             0xe8, 0x55, 0x2d, 0x16 };
    want = lsbBits(sync, sizeof(sync));
    for (unsigned i = 0; i < DSTAR_TX_FRAME_BITS; i++)
        CHECK(f[i] == want[i]);

    /* The end: MMDVM's 0x55 x 4, 0xC8 0x7A */
    uint8_t e[DSTAR_TX_END_BITS];
    REQUIRE(dstarTx_end(e) == DSTAR_TX_END_BITS);
    const uint8_t end[] = { 0x55, 0x55, 0x55, 0x55, 0xc8, 0x7a };
    want = lsbBits(end, sizeof(end));
    for (unsigned i = 0; i < 48; i++)
        CHECK(e[i] == want[i]);
}

TEST_CASE("D-STAR slow data as ircDDBGateway lays it out", "[dstar][ref]")
{
    static struct dstarTxCall c;
    dstarTx_init(&c, "N0CALL", "", "CQCQCQ", "", "", "Super62");
    std::vector<uint8_t> hb(DSTAR_TX_HEADER_BITS);
    dstarTx_header(&c, hb.data());

    std::vector<std::vector<uint8_t>> frames;
    for (unsigned n = 0; n < 4 * DSTAR_SUPERFRAME; n++) {
        uint8_t f[DSTAR_TX_FRAME_BITS];
        dstarTx_frame(&c, NULL, f);
        frames.push_back(std::vector<uint8_t>(f, f + DSTAR_TX_FRAME_BITS));
    }

    /* A filler half block as sent: MMDVMHost's DSTAR_NULL_SLOW_DATA_BYTES */
    const uint8_t nullData[] = { 0x16, 0x29, 0xf5 };
    std::vector<uint8_t> want = lsbBits(nullData, 3);
    for (unsigned i = 0; i < 24; i++)
        CHECK(frames[9][72 + i] == want[i]);

    const char *text = "Super62             ";
    for (unsigned sf = 0; sf < 4; sf++) {
        for (unsigned k = 0; k < 10; k++) {
            uint8_t b[6], w[6];
            block(frames, sf * DSTAR_SUPERFRAME + 1 + 2 * k, b);
            memset(w, 0x66, sizeof(w));
            if ((sf % 2) == 0 && k < 4) {
                w[0] = (uint8_t)(0x40 | k);
                memcpy(&w[1], &text[5 * k], 5);
            } else if ((sf % 2) == 1 && k < 8) {
                w[0] = 0x55;
                memcpy(&w[1], &c.header[5 * k], 5);
            } else if ((sf % 2) == 1 && k == 8) {
                w[0] = 0x51;
                w[1] = c.header[40];
            }
            CHECK(memcmp(b, w, 6) == 0);
        }
    }
}

TEST_CASE("D-STAR voice bits carry MMDVMHost's FEC", "[dstar][ref]")
{
    for (const VoiceRef &v : voiceRefs) {
        std::vector<uint8_t> bits = lsbBits(v.bytes, 9);
        char fr[4][24];
        dstarVoice_unpack(bits.data(), fr);

        /* C0, mbelib's row 0 from place 23 down: Golay(24,12) of a */
        uint32_t c0 = 0;
        for (int j = 23; j >= 0; j--)
            c0 = (c0 << 1) | (uint32_t)fr[0][j];
        CHECK(c0 == golay24(v.a));

        /* C1, row 1 from place 22 down, then its parity in row 2 place 10:
         * Golay(24,12) of b under the PRNG seeded with a */
        uint32_t c1 = 0;
        for (int j = 22; j >= 0; j--)
            c1 = (c1 << 1) | (uint32_t)fr[1][j];
        c1 = (c1 << 1) | (uint32_t)fr[2][10];
        CHECK((c1 ^ prng24(v.a)) == golay24(v.b));

        /* And back to the same bytes */
        uint8_t back[9];
        dstarVoice_pack(fr, back);
        CHECK(memcmp(back, v.bytes, 9) == 0);
    }
}

TEST_CASE("D-STAR ones are the positive deviation (JARL Ap1.5)",
          "[dstar][ref]")
{
    static struct gmskMod m;
    dstarMod_init(&m, 10.0f); /* 10 a Hz */
    std::vector<uint8_t> ones(40, 1), zeros(40, 0);
    std::vector<int16_t> out(40 * GMSK_MOD_SPS);
    gmskMod_bits(&m, ones.data(), 40, out.data());
    CHECK(out.back() > 11900);
    CHECK(out.back() < 12100);
    gmskMod_bits(&m, zeros.data(), 40, out.data());
    CHECK(out.back() < -11900);
    CHECK(out.back() > -12100);
}
