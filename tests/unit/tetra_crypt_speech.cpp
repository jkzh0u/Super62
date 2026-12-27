/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * TEA-encrypted speech with its key: libtetra's channel coder and TEA, then
 * the receiver's status and speech paths, down to the frames saved.
 */

#include <catch2/catch_test_macros.hpp>
#include <array>
#include <cstring>
#include <vector>
#include <openacelp.h>
#include <tetra/tetra.h>
#include <tetra/tetra_crypto.h>
#include <tetra/tetra_speech.h>
#include <tetra/tetra_tx.h>
#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "protocols/TETRA/TetraSpeech.h"
#include "protocols/TETRA/TetraStatus.h"

typedef std::array<uint8_t, 137> frame_t;

/* The frames handed to be saved, after channel decoding and deciphering */
static std::vector<frame_t> saved;
static std::vector<uint8_t> savedBad;

/* ---- Stubs: no speaker, a clock ---- */

extern "C" {

long long getTick()
{
    static long long t = 100000;
    return t += 30;
}

void sleepFor(unsigned int, unsigned int)
{
}

void platform_ledOn(led_t)
{
}

void platform_ledOff(led_t)
{
}

pathId audioPath_request(enum AudioSource, enum AudioSink, enum AudioPriority)
{
    return 1;
}

enum PathStatus audioPath_getStatus(const pathId)
{
    return PATH_CLOSED;
}

void audioPath_release(const pathId)
{
}

streamId audioStream_start(const pathId, stream_sample_t *const, const size_t,
                           const uint32_t, const uint8_t)
{
    return -1;
}

void audioStream_stop(const streamId)
{
}

stream_sample_t *outputStream_getIdleBuffer(const streamId)
{
    return NULL;
}

bool outputStream_sync(const streamId, const bool)
{
    return false;
}

const oa_tables_t oa_tables_tetra = {};

void oa_dec_init(oa_dec_t *, const oa_tables_t *)
{
}

void oa_dec_frame(oa_dec_t *, const uint8_t[OA_FRAME_BITS], int,
                  int16_t[OA_FRAME_SAMPLES])
{
}

void tetraCallRec_frame(const uint8_t *bits, uint8_t bfi)
{
    frame_t f;
    memcpy(f.data(), bits, f.size());
    saved.push_back(f);
    savedBad.push_back(bfi);
}

bool tetraConfig_alarmBeep(void)
{
    return false;
}
}

/* ---- A ciphered slot as the air carries it ---- */

static frame_t randomFrame(uint32_t seed)
{
    frame_t f;
    for (uint8_t &bit : f) {
        seed = seed * 1103515245u + 12345u;
        bit = (seed >> 16) & 1;
    }
    return f;
}

static std::array<uint8_t, TETRA_TCH_KSS_BITS>
keystream(enum tetra_tea_algorithm algorithm, uint8_t fn)
{
    const uint8_t eck[TETRA_TEA_KEY_BYTES] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
    struct tetra_time time = {};
    time.tn = 2;
    time.fn = fn;
    time.mn = 7;

    uint32_t iv;
    uint8_t bytes[(TETRA_TCH_KSS_BITS + 7) / 8];
    REQUIRE(tetra_tea_build_iv(&time, 99, TETRA_TEA_DOWNLINK, &iv));
    REQUIRE(tetra_tea_generate(algorithm, iv, eck, sizeof(bytes), bytes));

    std::array<uint8_t, TETRA_TCH_KSS_BITS> ks;
    for (size_t i = 0; i < ks.size(); i++)
        ks[i] = (bytes[i / 8] >> (7 - i % 8)) & 1;
    return ks;
}

/* Encryption comes before channel coding: B1 takes the first keystream bit */
static frame_t cipher(frame_t f, const uint8_t *ks)
{
    for (size_t i = 0; i < f.size(); i++)
        f[i] ^= ks[i];
    return f;
}

static void send(const int8_t *bits, enum tetra_half first, uint16_t call,
                 const uint8_t *ks, bool encrypted)
{
    struct tetra_event ev = {};
    ev.type = TETRA_EV_TRAFFIC;
    ev.mode = TETRA_MODE_TMO;
    ev.u.traffic.time.tn = 2;
    ev.u.traffic.call_id = call;
    ev.u.traffic.talker_ssi = 1000u + call;
    ev.u.traffic.encrypted = encrypted;
    ev.u.traffic.half[0] = first;
    ev.u.traffic.half[1] = TETRA_HALF_TCH;
    ev.u.traffic.bits = bits;
    ev.u.traffic.cipher_keystream = ks;
    tetraStatus_onEvent(NULL, &ev);
}

static struct tetraStatus start()
{
    saved.clear();
    savedBad.clear();
    tetraStatus_reset();
    tetraSpeech_start();
    struct tetraStatus ts;
    tetra_getStatus(&ts);
    return ts;
}

TEST_CASE("Encrypted speech with its key is played and saved", "[tetra]")
{
    uint16_t call = 10;
    for (auto algorithm : { TETRA_TEA1, TETRA_TEA2, TETRA_TEA3 }) {
        start();
        for (uint8_t fn = 1; fn <= 6; fn++) {
            frame_t a = randomFrame(fn), b = randomFrame(fn + 100u);
            auto ks = keystream(algorithm, fn);
            frame_t ca = cipher(a, ks.data()), cb = cipher(b, &ks[137]);
            uint8_t coded[432];
            int8_t soft[432];
            tetra_speech_encode_slot(ca.data(), cb.data(), coded);
            for (int i = 0; i < 432; i++)
                soft[i] = coded[i] ? 64 : -64;

            saved.clear();
            savedBad.clear();
            send(soft, TETRA_HALF_TCH, call, ks.data(), true);

            REQUIRE(saved.size() == 2);
            REQUIRE(savedBad[0] == 0);
            REQUIRE(savedBad[1] == 0);
            REQUIRE(saved[0] == a);
            REQUIRE(saved[1] == b);
        }

        struct tetraStatus ts;
        tetra_getStatus(&ts);
        REQUIRE(ts.callEncrypted);
        REQUIRE(ts.callDecrypted);
        REQUIRE(ts.recent.entry[0].encrypted);
        REQUIRE(ts.recent.entry[0].voice);
        tetraSpeech_stop();
        call++;
    }
}

TEST_CASE("Encrypted speech after a stolen half is deciphered", "[tetra]")
{
    start();
    frame_t b = randomFrame(42);
    auto ks = keystream(TETRA_TEA2, 3);
    frame_t cb = cipher(b, &ks[216]);
    uint8_t coded[216];
    int8_t soft[432] = {};
    tetra_speech_encode_half(cb.data(), coded);
    for (int i = 0; i < 216; i++)
        soft[216 + i] = coded[i] ? 64 : -64;

    send(soft, TETRA_HALF_STOLEN_C, 20, ks.data(), true);

    REQUIRE(saved.size() == 2);
    REQUIRE(savedBad[1] == 0);
    REQUIRE(saved[1] == b);
    tetraSpeech_stop();
}

TEST_CASE("Encrypted speech without a key stays silent", "[tetra]")
{
    start();
    int8_t soft[432] = {};
    send(soft, TETRA_HALF_TCH, 30, NULL, true);

    struct tetraStatus ts;
    tetra_getStatus(&ts);
    REQUIRE(saved.empty());
    REQUIRE(ts.callEncrypted);
    REQUIRE_FALSE(ts.callDecrypted);
    REQUIRE_FALSE(ts.recent.entry[0].voice);
    tetraSpeech_stop();
}
