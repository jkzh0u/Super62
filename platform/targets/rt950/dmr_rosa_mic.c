/*
 * SPDX-FileCopyrightText: Copyright 2026 Rosa RT-950 Pro authors
 * SPDX-FileCopyrightText: Copyright 2020-2027 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The live microphone of a DMR call, from Rosa 1.48d for the RT-950 Pro
 * (voice_input() in its src/drivers/m17_tx_hw.c, with its measured tables),
 * cut down to its DMR direct-mode case. Rosa is GPL-3.0-or-later and builds
 * on Hertzz58's firmware; its authors and credits:
 * https://github.com/donttellmeimcute/dm32-web-cps-flasher
 *
 * The radio's microphone and the DAC share a line on the board, and the chip
 * that does not transmit takes that line to the converter. What the DAC sent
 * is predicted with the measured response (the DAC's output buffered, into the
 * second chip's PA2), its size and fraction of a sample fitted every 5 ms,
 * and subtracted. Then: low-pass, noise gate, level, and a limiter.
 */

#include <string.h>
#include "dmr_rosa_mic.h"

#define TAPS 98
#define MIDDLE 1264 /* What PA2 rests at */

/* Taps in reverse time order, and their derivative by a fraction of a sample */
static const int16_t echo[TAPS] = {
    -1, -5, -17, -37, -54, -62, -55, -39, -42, -69, -105,
    -143, -157, -142, -111, -84, -84, -112, -156, -190, -194, -168,
    -136, -111, -113, -155, -206, -236, -232, -195, -146, -118, -139,
    -193, -249, -275, -261, -202, -143, -124, -148, -211, -270, -277,
    -235, -149, -77, -64, -96, -168, -217, -197, -111, 15, 113,
    135, 88, 14, -22, 35, 187, 382, 532, 581, 529, 444,
    409, 508, 755, 1056, 1301, 1415, 1360, 1209, 1104, 1146, 1367,
    1680, 1907, 1862, 1421, 593, -462, -1481, -2233, -2563, -2455, -2019,
    -1430, -864, -422, -155, -38, -3, 11, 21, 32, 30,
};
static const int16_t echoSlope[TAPS] = {
    3, 8, 16, 18, 12, 0, -11, -6, 15, 31, 37,
    26, 0, -23, -29, -13, 14, 36, 39, 19, -11, -29,
    -29, -11, 22, 46, 40, 13, -21, -43, -38, -4, 38,
    55, 41, 6, -37, -59, -39, 3, 44, 61, 33, -18,
    -64, -79, -43, 9, 52, 61, 14, -53, -106, -112, -60,
    12, 60, 55, -10, -105, -174, -173, -100, 2, 69, 60,
    -32, -173, -274, -273, -179, -29, 103, 128, 32, -131, -267,
    -270, -91, 243, 635, 941, 1037, 886, 541, 111, -272, -512,
    -577, -504, -355, -192, -76, -25, -12, -10, -4, 2,
};

static inline void predict(const int16_t *x, float *a, float *d)
{
    int32_t v = 0, w = 0;
    x -= 125;
    for (unsigned k = 0; k < TAPS; k += 2) {
#if defined(__ARM_FEATURE_DSP)
        int32_t val, ca, cd;
        __builtin_memcpy(&val, x + k, 4);
        __builtin_memcpy(&ca, echo + k, 4);
        __builtin_memcpy(&cd, echoSlope + k, 4);
        __asm("smlad %0,%1,%2,%0" : "+r"(v) : "r"(val), "r"(ca));
        __asm("smlad %0,%1,%2,%0" : "+r"(w) : "r"(val), "r"(cd));
#else
        v += x[k] * echo[k] + x[k + 1] * echo[k + 1];
        w += x[k] * echoSlope[k] + x[k + 1] * echoSlope[k + 1];
#endif
    }
    *a = v / 16384.f;
    *d = w / 16384.f;
}

void rosaMic_start(struct rosaMic *m)
{
    memset(m, 0, sizeof(*m));
    m->gain = 50;
}

/* The whole-sample delay, -6 to 6, that leaves the least: the two timers are
 * synchronous, but the chip's start is not */
static int delay(const struct rosaMic *m, const int16_t *x,
                 const uint16_t *adc)
{
    float best = 1.e12f;
    int shift = 0;
    for (int r = -6; r <= 6; r++) {
        float e = 0;
        for (unsigned j = 4; j < ROSA_MIC_FRAME; j += 10) {
            float z, d;
            predict(x + 3 * j + r, &z, &d);
            float diff = (int)adc[j] - MIDDLE - z;
            e += diff * diff;
        }
        /* Not changed for a marginal gain while speech is mixed in */
        if (m->echoValid && r == m->echoShift)
            e *= .72f;
        if (e < best) {
            best = e;
            shift = r;
        }
    }
    return shift;
}

void rosaMic_frame(struct rosaMic *m, const int16_t *ref, const uint16_t *adc,
                   int16_t *pcm)
{
    const int16_t *x = ref + ROSA_MIC_PAST;
    const int shift = delay(m, x, adc);
    const float lowpass = .735f;
    float clean[ROSA_MIC_FRAME];
    float power = 0, rawpower = 0, peak = 0;

    for (unsigned b = 0; b < ROSA_MIC_FRAME; b += 40) {
        float a[40], d[40], y[40], am = 0, dm = 0, ym = 0;
        for (int j = 0; j < 40; j++) {
            unsigned i = b + j;
            predict(x + 3 * i + shift, a + j, d + j);
            y[j] = (int)adc[i] - MIDDLE;
            am += a[j];
            dm += d[j];
            ym += y[j];
        }
        am *= .025f;
        dm *= .025f;
        ym *= .025f;
        float aa = 1000, dd = 1000, ad = 0, ay = 1000, dy = 0;
        for (int j = 0; j < 40; j++) {
            float u = a[j] - am, w = d[j] - dm, t = y[j] - ym;
            aa += u * u;
            dd += w * w;
            ad += u * w;
            ay += u * t;
            dy += w * t;
            rawpower += t * t;
        }
        float det = aa * dd - ad * ad;
        float gain = (ay * dd - dy * ad) / det;
        float lag = (dy * aa - ay * ad) / det;
        if (gain < -0.4f || gain > 1.6f || lag < -1.2f || lag > 1.2f) {
            gain = 1;
            lag = 0;
        }
        /* Speech must not retune the echo's filter every 5 ms: slewed across
         * the samples */
        if (!m->echoValid || m->echoShift != shift) {
            m->echoGain = gain;
            m->echoLag = lag;
            m->echoShift = shift;
            m->echoValid = true;
        }
        float dg = (gain - m->echoGain) * .009f;
        float dl = (lag - m->echoLag) * .009f;
        if (aa < 16000.f)
            dg = dl = 0.f;
        for (int j = 0; j < 40; j++) {
            m->echoGain += dg;
            m->echoLag += dl;
            float u = y[j] - m->echoGain * a[j] - m->echoLag * d[j];
            m->base += .135f * (u - m->base);
            float v = u - m->base;
            m->lp1 += lowpass * (v - m->lp1);
            m->lp2 += lowpass * (m->lp1 - m->lp2);
            m->lp3 += lowpass * (m->lp2 - m->lp3);
            clean[b + j] = m->lp3;
            power += m->lp3 * m->lp3;
            float mag = m->lp3 < 0.f ? -m->lp3 : m->lp3;
            if (mag > peak)
                peak = mag;
        }
    }
    power /= ROSA_MIC_FRAME;
    rawpower /= ROSA_MIC_FRAME;
    const unsigned block = m->blocks++;

    /* The gate: hysteresis, and weak consonants held after an onset */
    float noise = 14.f + .00119f * rawpower;
    float ratio = power / noise;
    if (block && ratio > (block < 3 ? 3.f : 1.85f))
        m->hold = 9;
    else if (m->hold)
        --m->hold;
    float above = ratio - .78f;
    float target = (m->hold && above > 0.f) ? above / (above + .65f) : 0.f;
    if (target >= m->gate)
        m->gate = target;
    else
        m->gate += (m->hold ? .32f : .68f) * (target - m->gate);
    if (m->gate < .035f)
        m->gate = 0.f;
    const float gate = block ? m->gate : 0.f;

    /* The level, its peaks held below 3800 before the encoder */
    float g = 72.f;
    while (g * g * power > 5700000.f && g > 4.f)
        g *= .8f;
    m->gain = g < m->gain ? g : m->gain + .08f * (g - m->gain);
    while (m->gain > 1.f && power * m->gain * m->gain > 1400000.f)
        m->gain *= .90f;
    if (peak * m->gain > 3800.f)
        m->gain = 3800.f / peak;

    const float next = m->gain * gate;
    /* Reductions slewed over 2 ms, not a step at the frame's first sample */
    const unsigned ramp = next < m->envelope ? 16u : ROSA_MIC_FRAME;
    const float step = (next - m->envelope) / ramp;
    for (unsigned i = 0; i < ROSA_MIC_FRAME; i++) {
        if (i < ramp)
            m->envelope += step;
        else
            m->envelope = next;
        float sample = clean[i] * m->envelope;
        float mag = sample < 0.f ? -sample : sample;
        if (mag > 3000.f) {
            mag = 3800.f - 640000.f / (mag - 2200.f);
            sample = sample < 0.f ? -mag : mag;
        }
        pcm[i] = (int16_t)(sample > 30000   ? 30000
                           : sample < -30000 ? -30000
                                             : (int)sample);
    }
    m->envelope = next;
}
