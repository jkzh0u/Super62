/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The microphone's level (core/mic_agc.h): each step of Settings > Transmit >
 * Mic gain changes what the encoder gets, up or down, for quiet and loud
 * speech, with nothing clipped and no more noise from an idle microphone.
 */

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdlib>
#include <random>
#include <vector>
#include "core/mic_agc.h"

namespace
{

constexpr size_t FRAME = 160;

/**
 * Something like speech at 8 kHz: a 120 Hz buzz with two resonances, in
 * syllables of different loudness with pauses, over the microphone's noise.
 */
std::vector<float> speech(float peak, size_t frames)
{
    std::mt19937 rng(1);
    std::normal_distribution<float> noise(0.0f, 3.0f / 32768.0f);
    std::vector<float> x(frames * FRAME);
    float y1[2] = {}, y2[2] = {}, max = 0.0f;
    for (size_t i = 0; i < x.size(); i++) {
        float t = (float)i / 8000.0f;
        static const float loud[4] = { 1.0f, 0.35f, 0.7f, 0.0f };
        float syllable = std::sin((float)M_PI * std::fmod(t * 4.0f, 1.0f));
        float in = (i % 67 == 0) ? loud[(size_t)(t * 4.0f) % 4] * syllable
                                 : 0.0f;
        float out = 0.0f;
        const float hz[2] = { 600.0f, 1500.0f };
        for (int k = 0; k < 2; k++) {
            float y = in + 1.9f * std::cos(2.0f * (float)M_PI * hz[k] / 8000.0f)
                               * y1[k]
                    - 0.9025f * y2[k];
            y2[k] = y1[k];
            y1[k] = y;
            out += y;
        }
        x[i] = out;
        max = std::fmax(max, std::fabs(out));
    }
    for (float &v : x)
        v = v * peak / max + noise(rng);
    return x;
}

struct Level {
    float rms;  /* dB of full scale */
    float peak; /* Of full scale */
};

/** Run it all, and measure from the third second on */
Level run(std::vector<float> x, int8_t steps, float target, float quietGain)
{
    struct micAgc agc;
    micAgc_init(&agc, target, quietGain);
    for (size_t i = 0; i + FRAME <= x.size(); i += FRAME)
        micAgc_process(&agc, micAgc_trim(steps), &x[i], FRAME);

    float sum = 0.0f, peak = 0.0f;
    for (size_t i = 0; i < x.size(); i++) {
        peak = std::fmax(peak, std::fabs(x[i]));
        if (i >= 16000)
            sum += x[i] * x[i];
    }
    return { 10.0f * std::log10(sum / (float)(x.size() - 16000) + 1e-12f),
             peak };
}

} // namespace

TEST_CASE("Each mic gain step is louder than the last, none clips",
          "[mic][agc]")
{
    for (float target : { 0.5f }) {             /* Every digital mode's */
        for (float in : { 0.01f, 0.02f, 0.1f, 0.5f, 1.0f }) {
            std::vector<float> x = speech(in, 300);
            float level[9];
            for (int s = -4; s <= 4; s++) {
                INFO("input " << in << ", target " << target << ", step "
                              << s);
                Level l = run(x, (int8_t)s, target, 0.0f);
                level[s + 4] = l.rms;
                CHECK(l.peak < 1.0f);
                if (s <= 0) {
                    /* Not even rounded off (SOFT_KNEE): heard as clipping */
                    CHECK(l.peak < 0.7f);
                }
                if (s > -4) {
                    CHECK(l.rms > level[s + 3] + 0.3f);
                }
                if (s <= 0 && s > -4) {
                    /* Downwards nothing limits: the whole 3 dB */
                    CHECK(l.rms > level[s + 3] + 2.0f);
                }
            }
            /* This test voice has few quiet parts to lift: real speech gains
             * 8 to 10 dB. The limiter keeps the peaks */
            CHECK(level[8] - level[4] > 3.0f);
            CHECK(level[4] - level[0] > 9.0f);
        }
    }
}

TEST_CASE("Quiet and loud speech come out alike", "[mic][agc]")
{
    float far = run(speech(0.02f, 300), 0, 0.5f, 0.0f).rms;
    float close = run(speech(0.5f, 300), 0, 0.5f, 0.0f).rms;
    CHECK(std::fabs(far - close) < 2.0f);
}

TEST_CASE("A louder setting does not raise an idle microphone's noise",
          "[mic][agc]")
{
    std::vector<float> idle = speech(0.0f, 300);

    /* Silence for the vocoders */
    for (int s = -4; s <= 4; s++)
        CHECK(run(idle, (int8_t)s, 0.5f, 0.0f).peak == 0.0f);

    /* The fixed gain it always had for M17 */
    float usual = run(idle, 0, 0.5f, 13.0f).rms;
    CHECK(usual < -55.0f);
    CHECK(run(idle, 4, 0.5f, 13.0f).rms <= usual + 0.1f);
    CHECK(run(idle, -4, 0.5f, 13.0f).rms < usual - 9.0f);
}

TEST_CASE("An overdriven microphone never passes full scale", "[mic][agc]")
{
    std::vector<float> square(100 * FRAME);
    for (size_t i = 0; i < square.size(); i++)
        square[i] = (i < 40 * FRAME) ? 0.004f : ((i / 13) & 1) ? 1.0f : -1.0f;
    for (int s = -4; s <= 4; s++)
        CHECK(run(square, (int8_t)s, 0.5f, 13.0f).peak < 1.0f);
}

TEST_CASE("FM's gain: none at 0, louder up to half of full scale",
          "[mic][fm]")
{
    for (int x = -32768; x <= 32767; x += 7) {
        CHECK(micAgc_fm((int16_t)x, 256) == x);

        int last = 0;
        for (int s = -4; s <= 4; s++) {
            int32_t gain = (int32_t)(micAgc_trim((int8_t)s) * 256.0f);
            int y = micAgc_fm((int16_t)x, gain);
            /* The same sign, never less than the step below */
            CHECK((long)y * x >= 0);
            CHECK(std::abs(y) >= last);
            /* Never past what is reached without it, nor half scale */
            if (s > 0)
                CHECK(std::abs(y) <= std::max(std::abs(x), 16384));
            last = std::abs(y);
        }
    }
    CHECK(micAgc_fm(500, 1024) == 2000);
    CHECK(micAgc_fm(-500, 64) == -125);
}

TEST_CASE("FM's gain: 3 dB a step where nothing limits", "[mic][fm]")
{
    /* Up to 6 % of full scale: speech at arm's length is 1-2 % */
    for (int16_t x : { 327, 655, 2000 }) {
        for (int s = -4; s <= 4; s++) {
            INFO("sample " << x << ", step " << s);
            int32_t gain = (int32_t)(micAgc_trim((int8_t)s) * 256.0f);
            float db = 20.0f * std::log10((float)micAgc_fm(x, gain) / x);
            CHECK(std::fabs(db - 3.0f * (float)s) < 0.25f);
        }
    }
}

TEST_CASE("A setting out of range is the usual level", "[mic]")
{
    CHECK(micAgc_trim(0) == 1.0f);
    CHECK(micAgc_trim(5) == 1.0f);
    CHECK(micAgc_trim(-5) == 1.0f);
    CHECK(micAgc_trim(4) == 4.0f);
}
