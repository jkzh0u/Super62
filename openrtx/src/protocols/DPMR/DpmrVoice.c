/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdlib.h>
#include <string.h>
#include "protocols/DMR/DmrVoice.h"
#include "protocols/DPMR/DpmrCoding.h"
#include "protocols/DPMR/DpmrVoice.h"
#include "protocols/NXDN/NxdnCrypt.h"
#include "protocols/P25/P25Coding.h"

/*
 * The mean jump from frame to frame of the upper four bits of the gain and
 * of the pitch, together. On 1872 frames of two real calls it was 4 (at most
 * 8.5 over 16 frames, 6.7 over 32), and 10.6 (hardly ever under 8 over 32)
 * once they were scrambled with one key and descrambled with another. In
 * tenths; between 16 frames, the fewest judged, and 32 the limit goes down.
 */
#define FRAMES_MIN 16
#define FRAMES_FULL 32
#define WRONG_MIN 92  /* At 16 frames */
#define WRONG_FULL 80 /* From 32 on */
#define RIGHT_AGAIN 70

unsigned dpmrVoice_firstWord(const uint8_t *bits, uint16_t *data)
{
    dmrAmbeSoftFrame fr;
    uint32_t word = 0;
    dmrVoice_softFrame(bits, NULL, fr);
    for (unsigned i = 0; i < 24; i++)
        word |= (uint32_t)(fr[0][i].bit & 1) << i;
    int e = p25_golay24Decode(word, data);
    return (e < 0) ? 4 : (unsigned)e;
}

void dpmrVoice_init(struct dpmrVoice *v)
{
    memset(v, 0, sizeof(*v));
    v->gain = -1;
    v->pitch = -1;
}

static void judge(struct dpmrVoice *v)
{
    if (v->count < FRAMES_MIN)
        return;
    unsigned sum = 0;
    for (unsigned i = 0; i < v->count; i++)
        sum += v->steps[i];
    unsigned mean = 10 * sum / v->count;
    unsigned limit = WRONG_FULL;
    if (v->count < FRAMES_FULL)
        limit += (WRONG_MIN - WRONG_FULL) * (FRAMES_FULL - v->count)
               / (FRAMES_FULL - FRAMES_MIN);
    if (mean > limit)
        v->wrong = true;
    else if (mean < RIGHT_AGAIN)
        v->wrong = false;
}

static void frame(struct dpmrVoice *v, const uint8_t *bits, unsigned pos)
{
    /* The first code word's 12 data bits: the upper four of the pitch, the
     * voicing and the gain */
    char d[49] = { 0 };
    uint16_t data;
    if (dpmrVoice_firstWord(bits, &data) > 3) {
        v->pitch = -1;
        return;
    }
    for (unsigned i = 0; i < 12; i++)
        d[i] = (char)((data >> (11 - i)) & 1);
    nxdnCrypt_frame(v->key, pos, d);
    int8_t pitch = (int8_t)(d[0] << 3 | d[1] << 2 | d[2] << 1 | d[3]);
    int8_t gain = (int8_t)(d[8] << 3 | d[9] << 2 | d[10] << 1 | d[11]);
    if (v->pitch >= 0) {
        v->steps[v->at] = (uint8_t)(abs(pitch - v->pitch)
                                    + abs(gain - v->gain));
        v->at = (uint8_t)((v->at + 1) % DPMR_VOICE_WINDOW);
        if (v->count < DPMR_VOICE_WINDOW)
            v->count++;
    }
    v->pitch = pitch;
    v->gain = gain;
}

enum dpmrKeyState dpmrVoice_scrambled(struct dpmrVoice *v, const uint8_t *bits,
                                      uint16_t key, uint8_t pos)
{
    if (key == 0 || key > NXDN_SCRAMBLER_KEY_MAX)
        return DPMR_KEY_NONE;
    if (key != v->key) {
        dpmrVoice_init(v);
        v->key = key;
    }
    for (unsigned i = 0; i < DPMR_TCH_FRAMES; i++)
        frame(v, &bits[i * DPMR_TCH_BITS], (pos + i) & 15u);
    judge(v);
    return v->wrong ? DPMR_KEY_WRONG : DPMR_KEY_OK;
}
