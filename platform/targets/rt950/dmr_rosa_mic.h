/*
 * SPDX-FileCopyrightText: Copyright 2026 Rosa RT-950 Pro authors
 * SPDX-FileCopyrightText: Copyright 2020-2027 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* The microphone while the DAC modulates (dmr_rosa_mic.c) */

#ifndef RT950_DMR_ROSA_MIC_H
#define RT950_DMR_ROSA_MIC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ROSA_MIC_FRAME 160 /* 20 ms at 8 kHz */
#define ROSA_MIC_PAST 140  /* DAC samples kept from before the frame */
/* The DAC's samples a frame is cleaned with: three for each of its own */
#define ROSA_MIC_REF (ROSA_MIC_PAST + 3 * ROSA_MIC_FRAME)

struct rosaMic {
    float lp1, lp2, lp3, base, gain, gate, envelope;
    float echoGain, echoLag;
    int echoShift;
    bool echoValid;
    unsigned hold, blocks;
};

/** Before a call's first frame */
void rosaMic_start(struct rosaMic *m);

/**
 * One frame of microphone, with what the DAC sent taken out of it.
 *
 * @param ref: ROSA_MIC_REF DAC samples about the middle (-2048 to 2047) at
 * 24 kHz, ref[ROSA_MIC_PAST] sent as adc[0] was taken, zeros before the start.
 * @param adc: ROSA_MIC_FRAME readings of the converter, 12 bits, 8 kHz.
 * @param pcm: speech out, peaks below 3800.
 */
void rosaMic_frame(struct rosaMic *m, const int16_t *ref, const uint16_t *adc,
                   int16_t *pcm);

/*
 * The frames of a call (audio_rt950.c): captured with the modulator's stream.
 * @return false while there is none ready.
 */
bool rt950_rosaMicRead(int16_t *pcm);

#ifdef __cplusplus
}
#endif

#endif
