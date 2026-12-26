/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MIC_AGC_H
#define MIC_AGC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The microphone's level on its way to a speech encoder, 20 ms of 8 kHz
 * speech at a time: an automatic gain that brings the speech to a level, the
 * user's setting (Settings > Transmit > Mic gain) moving that level and the
 * most the gain can be, and a limiter behind them, so that a louder setting
 * makes the speech denser rather than clipped. Every digital mode uses it
 * (DmrTxVoice.c; audio_codec.c for M17).
 */

/** Frames whose peaks the automatic gain looks back over: half a second */
#define MIC_AGC_PEAKS 25

/**
 * State of the microphone's automatic gain.
 */
struct micAgc {
    float target;               ///< Peak the speech is brought to at setting 0
    float quietGain;            ///< Gain on an idle microphone's noise, or 0
    float peaks[MIC_AGC_PEAKS]; ///< Peaks of the last frames, before the gain
    unsigned pos;               ///< The next of them to replace
    float gain;                 ///< Automatic gain, without the setting
    float boost;                ///< How much of a louder setting applies, 0-1
    float limit;                ///< The limiter's gain, 1 or less
    float last;                 ///< Gain at the end of the last frame
};

/**
 * Start a transmission.
 *
 * @param s: the state.
 * @param target: peak the speech is brought to, of full scale (0 to 1).
 * @param quietGain: gain while nobody speaks (nothing above the microphone's
 * own noise for half a second); 0 to send silence.
 */
void micAgc_init(struct micAgc *s, float target, float quietGain);

/**
 * The gain of the user's setting.
 *
 * @param steps: of 3 dB, -4 to 4.
 * @return the gain, 1 for 0 and for anything out of range.
 */
float micAgc_trim(int8_t steps);

/**
 * Bring a frame of speech to its level, in place.
 *
 * @param s: the state.
 * @param trim: micAgc_trim() of the setting.
 * @param x: the samples, full scale 1.0; never past it afterwards.
 * @param n: number of samples.
 * @return false if there was only the idle microphone's noise.
 */
bool micAgc_process(struct micAgc *s, float trim, float *x, size_t n);

/**
 * The setting on FM's microphone, a sample at a time with no memory. A louder
 * setting never takes a sample past half of full scale, as speech close to
 * the microphone reaches without it: the deviation is not raised beyond that.
 * Samples already louder pass unchanged, and setting 0 changes nothing.
 *
 * @param x: the sample.
 * @param gain: micAgc_trim() times 256.
 * @return the sample with the gain.
 */
int16_t micAgc_fm(int16_t x, int32_t gain);

#ifdef __cplusplus
}
#endif

#endif /* MIC_AGC_H */
