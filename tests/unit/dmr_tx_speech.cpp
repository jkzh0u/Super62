/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * DMR transmit speech hand-off (dmrTxSpeech in DmrTx.h): a burst takes its
 * three speech frames from the encoder, which makes one every 20 ms and now
 * and then one late. Simulated as OpMode_DMR.cpp times a call.
 */

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <random>
#include <vector>
#include "protocols/DMR/DmrTx.h"

namespace
{

/** A speech frame that carries its number in its first 16 bits */
void numbered(unsigned k, uint8_t bits[DMR_TX_AMBE_BITS])
{
    std::mt19937 rng(k);
    for (unsigned i = 0; i < DMR_TX_AMBE_BITS; i++)
        bits[i] = rng() & 1;
    for (unsigned i = 0; i < 16; i++)
        bits[i] = ((k + 1) >> (15 - i)) & 1;
}

/** The silence frame of the tests: number -1 */
void silent(uint8_t bits[DMR_TX_AMBE_BITS])
{
    memset(bits, 0, DMR_TX_AMBE_BITS);
    bits[20] = 1;
}

int numberOf(const uint8_t bits[DMR_TX_AMBE_BITS])
{
    uint8_t q[DMR_TX_AMBE_BITS];
    silent(q);
    if (memcmp(q, bits, DMR_TX_AMBE_BITS) == 0)
        return -1;
    unsigned v = 0;
    for (unsigned i = 0; i < 16; i++)
        v = (v << 1) | bits[i];
    return (int)v - 1;
}

enum Way {
    ORIGINAL, /* A burst takes three or goes silent (before 2026-12-19) */
    PREFILL,  /* As DmrTxVoice.c's take(): one frame spare at the start,
               * a late take repeats the last frame, then silence */
    BUFFER,   /* dmrTxSpeech: silence in front, a margin kept */
};

struct Run {
    std::vector<int> sent; /* Frame numbers in air order, -1 silence */
    unsigned holes;        /* Silent frames between two speech frames */
    unsigned silentBursts; /* Bursts with any silent frame, the start too */
    unsigned holeBursts;   /* Those after the first speech frame was sent */
};

/**
 * A call as txNext() times it: a burst is built a period (60 ms) before it
 * is sent, since the stream's second buffer is already playing (the three
 * headers go to the first two buffers at once, the first voice burst is
 * built at 120 ms), with the rtx thread up to 10 ms late. The microphone
 * starts offset ms after the call (audio path, thread start), frame f is
 * ready at offset + 20 (f + 1) ms plus up to jitter ms (encoding time), in
 * order.
 */
Run simulate(Way way, int offsetMs, int jitterMs, unsigned seed, unsigned bursts)
{
    std::mt19937 rng(seed);
    std::vector<double> ready;
    double prev = 0;
    for (unsigned f = 0; f < 3 * bursts + 64; f++) {
        double t = offsetMs + 20.0 * (f + 1)
                 + (jitterMs ? (double)(rng() % (unsigned)(jitterMs + 1)) : 0);
        prev = std::max(prev, t);
        ready.push_back(prev);
    }
    static dmrTxSpeech sp;
    dmrTxSpeech_reset(&sp);
    uint8_t sil[DMR_TX_AMBE_BITS];
    silent(sil);
    unsigned next = 0;
    bool primed = false;
    int lateRun = 0;
    Run r;
    r.silentBursts = r.holeBursts = 0;
    bool started = false;
    for (unsigned p = 0; p < bursts; p++) {
        double now = 120.0 + 60.0 * p + (double)(rng() % 11);
        uint8_t v[DMR_TX_BURST_FRAMES][DMR_TX_AMBE_BITS];
        unsigned avail = 0;
        while (next + avail < ready.size() && ready[next + avail] <= now)
            avail++;
        bool anySilent = false;
        if (way == BUFFER) {
            uint8_t one[DMR_TX_AMBE_BITS];
            while (sp.count < DMR_TX_BURST_FRAMES + DMR_TX_SPEECH_MARGIN
                   && ready[next] <= now) {
                numbered(next++, one);
                dmrTxSpeech_push(&sp, one);
            }
            dmrTxSpeech_burst(&sp, false, sil, v);
        } else {
            unsigned need = 3 + ((way == PREFILL && !primed) ? 1 : 0);
            if (avail >= need) {
                for (unsigned j = 0; j < 3; j++)
                    numbered(next++, v[j]);
                primed = true;
                lateRun = 0;
            } else if (way == PREFILL && primed) {
                /* The last frame once, then silence */
                for (unsigned j = 0; j < 3; j++, lateRun++)
                    memcpy(v[j], sil, DMR_TX_AMBE_BITS);
            } else {
                for (unsigned j = 0; j < 3; j++)
                    memcpy(v[j], sil, DMR_TX_AMBE_BITS);
            }
        }
        for (unsigned j = 0; j < 3; j++) {
            int n = numberOf(v[j]);
            r.sent.push_back(n);
            anySilent |= (n < 0);
        }
        if (anySilent) {
            r.silentBursts++;
            if (started)
                r.holeBursts++;
        }
        for (unsigned j = 0; j < 3; j++)
            if (v[j][0] || numberOf(v[j]) >= 0)
                started |= (numberOf(v[j]) >= 0);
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

TEST_CASE("DMR transmit speech: short bursts pad in front, keep a margin",
          "[dmr][tx]")
{
    static dmrTxSpeech s;
    dmrTxSpeech_reset(&s);
    uint8_t one[DMR_TX_AMBE_BITS], sil[DMR_TX_AMBE_BITS];
    uint8_t v[DMR_TX_BURST_FRAMES][DMR_TX_AMBE_BITS];
    silent(sil);
    for (unsigned k = 0; k < 5; k++) {
        numbered(k, one);
        dmrTxSpeech_push(&s, one);
    }
    /* Five in hand: two sent at the end of the burst, three kept */
    REQUIRE(dmrTxSpeech_burst(&s, false, sil, v) == 2);
    REQUIRE(numberOf(v[0]) == -1);
    REQUIRE(numberOf(v[1]) == 0);
    REQUIRE(numberOf(v[2]) == 1);
    REQUIRE(s.count == DMR_TX_SPEECH_MARGIN);
    for (unsigned k = 5; k < 8; k++) {
        numbered(k, one);
        dmrTxSpeech_push(&s, one);
    }
    REQUIRE(dmrTxSpeech_burst(&s, false, sil, v) == 3);
    for (unsigned j = 0; j < 3; j++)
        REQUIRE(numberOf(v[j]) == (int)(2 + j));
    /* The end: what is left first, silence after */
    REQUIRE(dmrTxSpeech_burst(&s, true, sil, v) == 3);
    REQUIRE(numberOf(v[0]) == 5);
    REQUIRE(numberOf(v[2]) == 7);
    REQUIRE(dmrTxSpeech_burst(&s, true, sil, v) == 0);
    REQUIRE(numberOf(v[0]) == -1);
    REQUIRE(s.shortBursts == 1);
    REQUIRE(s.silentFrames == 1);
    /* Never more than it holds */
    for (unsigned k = 0; k < DMR_TX_SPEECH_MAX + 4; k++)
        dmrTxSpeech_push(&s, one);
    REQUIRE(s.count == DMR_TX_SPEECH_MAX);
}

TEST_CASE("DMR transmit speech: no silence in the speech with encoder jitter",
          "[dmr][tx]")
{
    /* 10 s calls (167 bursts), every start offset of the microphone, each
     * frame ready up to 0 to 30 ms late (the C62 logs AMBE+2 encoding at up
     * to 28 ms a frame), 3 seeds each */
    for (int jitter : { 0, 20, 30, 50 }) {
        double holes[3] = { 0, 0, 0 }, bursts[3] = { 0, 0, 0 };
        double mid[3] = { 0, 0, 0 };
        unsigned runs = 0;
        for (int off = 0; off < 300; off += 15) {
            for (unsigned seed = 0; seed < 3; seed++) {
                for (int w = 0; w < 3; w++) {
                    Run r = simulate((Way)w, off, jitter, 100 * off + seed,
                                     167);
                    holes[w] += r.holes;
                    bursts[w] += r.silentBursts;
                    mid[w] += r.holeBursts;
                    if (w == BUFFER) {
                        /* Every frame in order, none dropped or repeated */
                        int expect = 0;
                        for (int n : r.sent)
                            if (n >= 0)
                                REQUIRE(n == expect++);
                        REQUIRE(expect > 3 * 100);
                    }
                }
                runs++;
            }
        }
        INFO("late up to " << jitter << " ms, per 10 s call (original, "
             "prefill, buffer): silent bursts " << bursts[ORIGINAL] / runs
             << ", " << bursts[PREFILL] / runs << ", " << bursts[BUFFER] / runs
             << "; of them after the speech began " << mid[ORIGINAL] / runs
             << ", " << mid[PREFILL] / runs << ", " << mid[BUFFER] / runs
             << "; silent frames inside the speech " << holes[ORIGINAL] / runs
             << ", " << holes[PREFILL] / runs << ", " << holes[BUFFER] / runs);
        CHECK(holes[BUFFER] <= holes[PREFILL]);
        CHECK(holes[PREFILL] <= holes[ORIGINAL]);
        CHECK(mid[BUFFER] <= mid[PREFILL]);
    }
}
