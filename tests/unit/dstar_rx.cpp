/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#include "protocols/DSTAR/DstarRx.h"

static void putBits(std::vector<uint8_t> &v, uint64_t pattern, unsigned n)
{
    for (unsigned i = n; i-- > 0;)
        v.push_back((pattern >> i) & 1);
}

static void putBytesLsb(std::vector<uint8_t> &v, const uint8_t *b, unsigned n)
{
    for (unsigned k = 0; k < n; k++)
        for (unsigned i = 0; i < 8; i++)
            v.push_back((b[k] >> i) & 1);
}

static void makeHeader(uint8_t h[41], const char *my, const char *sfx,
                       const char *ur, const char *rpt1, const char *rpt2)
{
    memset(h, ' ', 41);
    h[0] = h[1] = h[2] = 0;
    memcpy(&h[3], rpt2, strlen(rpt2));
    memcpy(&h[11], rpt1, strlen(rpt1));
    memcpy(&h[19], ur, strlen(ur));
    memcpy(&h[27], my, strlen(my));
    memcpy(&h[35], sfx, strlen(sfx));
}

struct tx {
    std::vector<uint8_t> bits;
    std::vector<std::vector<uint8_t> > voice;
};

/* Slow data blocks (6 bytes) spread over the frames after each sync */
static tx transmission(bool withHeader, unsigned frames,
                       const std::vector<std::vector<uint8_t> > &blocks)
{
    tx t;
    if (!withHeader) /* Joined in the middle of a frame */
        for (unsigned i = 0; i < 50; i++)
            t.bits.push_back(rand() & 1);
    if (withHeader) {
        putBits(t.bits, 0x5555555555555555ull, 64); /* Preamble */
        putBits(t.bits, DSTAR_FRAME_SYNC, 24);
        uint8_t h[41], coded[DSTAR_HEADER_BITS];
        makeHeader(h, "VE3ABC", "ID51", "CQCQCQ", "VE3RPT B", "VE3RPT G");
        dstar_encodeHeader(h, coded);
        t.bits.insert(t.bits.end(), coded, coded + DSTAR_HEADER_BITS);
    }
    unsigned b = 0, half = 0;
    for (unsigned f = 0; f < frames; f++) {
        std::vector<uint8_t> v(DSTAR_VOICE_BITS);
        for (auto &x : v)
            x = rand() & 1;
        t.voice.push_back(v);
        t.bits.insert(t.bits.end(), v.begin(), v.end());
        if (f % DSTAR_SUPERFRAME == 0) {
            putBits(t.bits, DSTAR_DATA_SYNC, 24);
            half = 0;
            continue;
        }
        uint8_t sd[3] = { 0x66, 0x66, 0x66 };
        if (!blocks.empty()) {
            memcpy(sd, &blocks[b % blocks.size()][3 * half], 3);
            if (half == 1)
                b++;
            half ^= 1;
        }
        for (unsigned k = 0; k < 3; k++)
            sd[k] ^= dstar_scrambler[k];
        putBytesLsb(t.bits, sd, 3);
    }
    putBits(t.bits, DSTAR_END_SYNC, 48);
    putBits(t.bits, 0x5555555555555555ull, 64);
    return t;
}

/* GMSK-ish: NRZ (1 negative), smoothed over half a bit, at 48 kHz */
static std::vector<int16_t> modulate(const std::vector<uint8_t> &bits,
                                     bool invert, float noise, float dc,
                                     double ppm)
{
    std::vector<int16_t> out;
    const double spb = 10.0 * (1.0 + ppm * 1e-6);
    float lp = 0;
    for (int i = 0; i < 4800; i++) /* Silence first */
        out.push_back((int16_t)(dc + noise * ((rand() / (float)RAND_MAX) - 0.5f)));
    double t = 0;
    for (size_t i = 0; i < bits.size(); i++) {
        float level = (bits[i] ^ (invert ? 1 : 0)) ? -6000.0f : 6000.0f;
        for (; t < (i + 1) * spb; t += 1.0) {
            lp += 0.35f * (level - lp);
            float n = noise * ((rand() / (float)RAND_MAX) - 0.5f);
            out.push_back((int16_t)(lp + dc + n));
        }
    }
    for (int i = 0; i < 4800; i++)
        out.push_back((int16_t)dc);
    return out;
}

struct heard {
    std::vector<dstarHeader> headers;
    std::vector<bool> late;
    std::vector<std::string> texts;
    std::vector<std::vector<uint8_t> > voice;
    unsigned ends = 0;
};

static void onEvent(void *user, const struct dstarEvent *ev)
{
    heard *h = (heard *)user;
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

static std::vector<std::vector<uint8_t> > textBlocks(const char *msg)
{
    std::vector<std::vector<uint8_t> > b;
    for (unsigned p = 0; p < 4; p++) {
        std::vector<uint8_t> blk(6);
        blk[0] = (uint8_t)(0x40 | p);
        for (unsigned i = 0; i < 5; i++)
            blk[1 + i] = (uint8_t)msg[5 * p + i];
        b.push_back(blk);
    }
    return b;
}

static unsigned voiceMatches(const heard &h, const tx &t)
{
    unsigned ok = 0;
    for (size_t i = 0; i < h.voice.size() && i < t.voice.size(); i++)
        ok += (h.voice[i] == t.voice[i]);
    return ok;
}

TEST_CASE("D-STAR header coding, with bit errors", "[dstar]")
{
    uint8_t h[41], out[41], bits[DSTAR_HEADER_BITS];
    makeHeader(h, "VA3XYZ", "", "CQCQCQ", "", "");
    dstar_encodeHeader(h, bits);
    REQUIRE(dstar_decodeHeader(bits, out));
    REQUIRE(memcmp(h, out, 41) == 0);
    /* Errors spread out, as the interleaver spreads a burst */
    for (unsigned i = 0; i < 10; i++)
        bits[37 + 61 * i] ^= 1;
    REQUIRE(dstar_decodeHeader(bits, out));
    REQUIRE(memcmp(h, out, 41) == 0);
    struct dstarHeader f;
    dstar_headerFields(out, &f);
    REQUIRE(std::string(f.my) == "VA3XYZ");
    REQUIRE(std::string(f.ur) == "CQCQCQ");
    REQUIRE(std::string(f.sfx) == "");
}

TEST_CASE("D-STAR receiver: header, voice, message, end", "[dstar]")
{
    srand(7);
    auto t = transmission(true, 63, textBlocks("Hello from Toronto! "));
    for (int inv = 0; inv < 2; inv++) {
        static struct dstarRx rx;
        heard h;
        dstarRx_init(&rx, onEvent, &h);
        auto s = modulate(t.bits, inv, 2500.0f, inv ? -900.0f : 700.0f,
                          inv ? -80.0 : 60.0);
        dstarRx_process(&rx, s.data(), (unsigned)s.size());
        REQUIRE(h.headers.size() == 1);
        REQUIRE_FALSE(h.late[0]);
        REQUIRE(std::string(h.headers[0].my) == "VE3ABC");
        REQUIRE(std::string(h.headers[0].sfx) == "ID51");
        REQUIRE(std::string(h.headers[0].ur) == "CQCQCQ");
        REQUIRE(std::string(h.headers[0].rpt1) == "VE3RPT B");
        REQUIRE(h.voice.size() == t.voice.size());
        REQUIRE(voiceMatches(h, t) >= t.voice.size() - 1);
        REQUIRE(h.texts.size() == 1);
        REQUIRE(h.texts[0] == "Hello from Toronto!");
        REQUIRE(h.ends == 1);
    }
}

TEST_CASE("D-STAR receiver joins late: the header from the slow data",
          "[dstar]")
{
    srand(11);
    uint8_t hdr[41];
    makeHeader(hdr, "VE3LTE", "", "CQCQCQ", "", "");
    uint16_t crc = dstar_crc(hdr, 39);
    hdr[39] = crc & 0xff;
    hdr[40] = crc >> 8;
    std::vector<std::vector<uint8_t> > blocks;
    for (unsigned k = 0; k < 9; k++) {
        std::vector<uint8_t> blk(6, 0x66);
        blk[0] = 0x55;
        for (unsigned i = 0; i < 5 && 5 * k + i < 41; i++)
            blk[1 + i] = hdr[5 * k + i];
        blocks.push_back(blk);
    }
    auto t = transmission(false, 84, blocks);
    static struct dstarRx rx;
    heard h;
    dstarRx_init(&rx, onEvent, &h);
    auto s = modulate(t.bits, false, 1500.0f, 0.0f, 0.0);
    dstarRx_process(&rx, s.data(), (unsigned)s.size());
    REQUIRE(h.headers.size() == 1);
    REQUIRE(h.late[0]);
    REQUIRE(std::string(h.headers[0].my) == "VE3LTE");
    /* The frames after the second data sync: the first one alone could be
     * noise, so the superframe after it is not played */
    REQUIRE(h.voice.size() == t.voice.size() - 1 - (DSTAR_SUPERFRAME - 1));
    REQUIRE(h.ends == 1);
}

TEST_CASE("D-STAR receiver: noise alone plays nothing", "[dstar]")
{
    srand(5);
    static struct dstarRx rx;
    heard h;
    dstarRx_init(&rx, onEvent, &h);
    /* A minute of random bits: data syncs pass now and then, never two a
     * superframe apart */
    std::vector<uint8_t> bits(4800 * 60);
    for (auto &b : bits)
        b = (uint8_t)(rand() & 1);
    auto s = modulate(bits, false, 1500.0f, 0.0f, 0.0);
    dstarRx_process(&rx, s.data(), (unsigned)s.size());
    REQUIRE(h.voice.empty());
    REQUIRE(h.ends == 0);
}
