/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AUDIO_CODEC_H
#define AUDIO_CODEC_H

#include "core/audio_path.h"
#include "hwconfig.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Initialise audio codec manager, allocating data buffers.
 *
 * This function allows recursive calls. However the number of times this
 * function is called must be balanced by an equal number of calls to the
 * terminate() function.
 */
void codec_init();

/**
 * Shutdown audio codec manager and deallocate data buffers.
 */
void codec_terminate();

/**
 * With CONFIG_STATIC_STACKS: stop the thread, whoever uses it, and wait for
 * its very end. For when its memory goes to something else: codec_terminate()
 * leaves it be while another user is left, and a thread that ended by itself
 * may still have to return.
 */
void codec_halt(void);

/**
 * Start encoding of audio data from a given audio source.
 * Only an encoding or decoding operation at a time is possible: in case there
 * is already an operation in progress, this function returns false.
 *
 * @param path: audio path for encoding source.
 * @return true on success, false on failure.
 */
bool codec_startEncode(const pathId path);

/**
 * The microphone's level when encoding (M17): what its automatic gain brings
 * the speech to, and the most that gain can be (core/mic_agc.h).
 *
 * @param steps: of 3 dB, -4 to 4; 0 the usual level.
 */
void codec_setMicGain(int8_t steps);

/**
 * Start dencoding of audio data sending the uncompressed samples to a given
 * audio destination.
 * Only an encoding or decoding operation at a time is possible: in case there
 * is already an operation in progress, this function returns false.
 *
 * @param path: audio path for decoded audio.
 * @return true on success, false on failure.
 */
bool codec_startDecode(const pathId path);

/**
 * Stop an ongoing encoding or decoding operation.
 *
 * @param path: audio path on which the encoding or decoding operation was
 * started.
 */
void codec_stop(const pathId path);

/**
 * Get current oprational status of the codec thread.
 *
 * @return true if the codec thread is active.
 */
bool codec_running();

/**
 * Get a compressed audio frame from the internal queue. Each frame is composed
 * of 8 bytes.
 *
 * @param frame: pointer to a destination buffer where to put the encoded frame.
 * @param blocking: if true the execution flow will be blocked whenever the
 * internal buffer is empty and resumed as soon as an encoded frame is available.
 * @return zero on success, -EAGAIN if the queue is empty and the function is
 * nonblocking or -EPERM if there is no encoding operation ongoing.
 */
int codec_popFrame(uint8_t *frame, const bool blocking);

/**
 * Push a a compressed audio frame to the internal queue for decoding.
 * Each frame is composed of 8 bytes.
 *
 * @param frame: frame to be pushed to the queue.
 * @param blocking: if true the execution flow will be blocked whenever the
 * internal buffer is full and resumed as soon as space for an encoded frame is
 * available.
 * @return zero on success, -EAGAIN if the queue is full and the function is
 * nonblocking or -EPERM if there is no decoding operation ongoing.
 */
int codec_pushFrame(const uint8_t *frame, const bool blocking);

/** What an encoder or decoder did, from its start to its stop */
struct codecReport {
    bool encoding;    /**< Else decoding */
    bool started;     /**< false: no memory for Codec2, no speech */
    uint32_t frames;  /**< Of 20 ms */
    uint32_t totalUs; /**< Time in Codec2, all the frames */
    uint32_t worstUs; /**< The slowest frame */
};

/**
 * Get the report of the last encoder or decoder, once, after it stopped.
 *
 * @param out: the report.
 * @return false if there is none, or it was taken already.
 */
bool codec_getReport(struct codecReport *out);

#ifdef CONFIG_ROGER_BEEP
/**
 * Encode these tones in place of the microphone, one 20 ms frame each (a
 * roger beep sent as speech).
 *
 * @param hz: one frequency a frame, 0 for a pause.
 * @param n: number of frames, at most ROGER_BEEP_MAX_FRAMES.
 */
void codec_sendTones(const uint16_t *hz, size_t n);

/** @return true once every tone frame asked for is encoded */
bool codec_tonesDone(void);
#endif

#ifdef __cplusplus
}
#endif

#endif
