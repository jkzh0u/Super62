/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/mic_agc.h"
#include <string.h>

/*
 * The automatic gain: down at once to keep the loudest of the last half
 * second at the target, up by 2% a frame at most (slow, so the noise between
 * words is not pumped up), between AGC_MIN and AGC_MAX. This radio's
 * microphone is quiet: speech peaks at 1-2 % of full scale at arm's length,
 * at 10-50 % up close.
 */
#define AGC_MIN 0.5f
#define AGC_MAX 32.0f
#define AGC_START 16.0f
#define AGC_RISE 1.02f
/*
 * Noise gate: when the loudest of the last half second (before the gain) is
 * below this, a fraction of full scale (about -50 dBFS: the microphone's
 * own noise, a peak of a few counts to a hundred), nobody speaks. Without it
 * the gain rose to AGC_MAX on the noise of an idle microphone and the vocoder
 * encoded that as a whirling, watery sound (2026-12-20). Speech, even
 * whispered, peaks far above. The half second keeps the gate open through
 * the pauses of speech; it opens on the first loud frame.
 */
#define GATE_PEAK 0.003f
/* In those pauses a louder setting fades out by this much a frame, so that
 * it does not raise the noise the open gate lets through */
#define BOOST_FALL 0.7f
/* Above this, a sample is eased toward full scale rather than clipped */
#define SOFT_KNEE 0.7f
/*
 * The limiter in front of it: over blocks of 2.5 ms, looking one block ahead within the
 * frame, down before a peak passes LIMIT, back up over some 15 ms: quick, so
 * that a louder setting lifts the weak sounds after each loud one. LIMIT is
 * just past SOFT_KNEE, which rounds it to 0.82: the gain follows the peaks
 * instead of the wave being reshaped, heard as clipping
 */
#define BLOCK 20
#define LIMIT 0.9f
#define LIMIT_RISE 0.16f

void micAgc_init(struct micAgc *s, float target, float quietGain)
{
    memset(s, 0, sizeof(*s));
    s->target = target;
    s->quietGain = quietGain;
    s->gain = AGC_START;
    s->limit = 1.0f;
    s->last = -1.0f; /* None yet */
}

float micAgc_trim(int8_t steps)
{
    static const float trim[9] = { 0.25f, 0.354f, 0.5f, 0.708f, 1.0f,
                                   1.413f, 2.0f, 2.825f, 4.0f };
    return (steps >= -4 && steps <= 4) ? trim[steps + 4] : 1.0f;
}

/** The largest magnitude of n samples */
static float peakOf(const float *x, size_t n)
{
    float max = 0.0f;
    for (size_t i = 0; i < n; i++) {
        float a = (x[i] < 0.0f) ? -x[i] : x[i];
        if (a > max)
            max = a;
    }
    return max;
}

/** A level eased above SOFT_KNEE toward full scale, never past it */
static float ease(float v)
{
    float a = (v < 0.0f) ? -v : v;
    if (a <= SOFT_KNEE)
        return v;
    float over = (a - SOFT_KNEE) / (1.0f - SOFT_KNEE);
    float eased = SOFT_KNEE + (1.0f - SOFT_KNEE) * over / (1.0f + over);
    return (v < 0.0f) ? -eased : eased;
}

bool micAgc_process(struct micAgc *s, float trim, float *x, size_t n)
{
    float framePeak = peakOf(x, n);
    s->peaks[s->pos] = framePeak;
    s->pos = (s->pos + 1) % MIC_AGC_PEAKS;
    float max = peakOf(s->peaks, MIC_AGC_PEAKS);

    bool speech = max >= GATE_PEAK;
    float gain;
    if (speech) {
        float want = s->target / max;
        if (want > AGC_MAX)
            want = AGC_MAX;
        if (want < AGC_MIN)
            want = AGC_MIN;
        if (want > AGC_RISE * s->gain)
            want = AGC_RISE * s->gain;
        s->gain = want;

        /* A quieter setting always, a louder one on speech only */
        s->boost = (framePeak >= GATE_PEAK) ? 1.0f : BOOST_FALL * s->boost;
        gain = s->gain
             * ((trim > 1.0f) ? 1.0f + (trim - 1.0f) * s->boost : trim);
    } else {
        /* The automatic gain is kept for when speech comes back */
        s->boost = 0.0f;
        gain = s->quietGain * ((trim < 1.0f) ? trim : 1.0f);
    }

    float next = peakOf(x, (n < BLOCK) ? n : BLOCK) * gain;
    for (size_t at = 0; at < n; at += BLOCK) {
        size_t len = (n - at < BLOCK) ? n - at : BLOCK;
        size_t ahead = at + len;
        float here = next;
        size_t aheadLen = (n - ahead < BLOCK) ? n - ahead : BLOCK;
        next = peakOf(&x[ahead], aheadLen) * gain;

        float peak = (next > here) ? next : here;
        float want = (peak > LIMIT) ? LIMIT / peak : 1.0f;
        if (want < s->limit)
            s->limit = want;
        else
            s->limit += LIMIT_RISE * (want - s->limit);

        /* From the last block's gain to this one's in a straight line; at
         * once only where the old gain would pass the limit */
        float to = gain * s->limit;
        float from = (s->last < 0.0f) ? to : s->last;
        if (from > to && here * from > LIMIT * gain)
            from = to;
        float step = (to - from) / (float)len;
        for (size_t i = 0; i < len; i++) {
            from += step;
            x[at + i] = ease(x[at + i] * from);
        }
        s->last = to;
    }
    return speech;
}

int16_t micAgc_fm(int16_t x, int32_t gain)
{
    const int32_t knee = 8192, room = 8192;
    int32_t a = (x < 0) ? -(int32_t)x : x;
    int32_t y = a * gain / 256;

    if (gain > 256) {
        if (y > knee) {
            int32_t over = y - knee;
            y = knee + over * room / (over + room);
        }
        if (y < a)
            y = a;
    }
    return (int16_t)((x < 0) ? -y : y);
}
