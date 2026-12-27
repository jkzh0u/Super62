/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_TETRA_SPEECH_H
#define OPENRTX_TETRA_SPEECH_H

#include <stdbool.h>
#include <stdint.h>
#include "core/audio_path.h"

#ifdef __cplusplus
extern "C" {
#endif

struct tetra_traffic;

/*
 * TETRA speech playback: libtetra's traffic slots -> speech frames (channel
 * decoding) -> OpenACELP -> 8 kHz audio on the speaker.
 *
 * A playback thread runs while the TETRA mode is enabled. It opens the
 * speaker path when speech arrives and releases it after one second of
 * silence.
 *
 * Built with CONFIG_TETRA_SPEECH (CMake option C62_TETRA_SPEECH); without it
 * these functions do nothing.
 */

/**
 * Start the playback thread.
 */
void tetraSpeech_start(void);

/**
 * Stop the playback thread and release the speaker.
 */
void tetraSpeech_stop(void);

/**
 * Queue the speech frames of a traffic slot. Call from the libtetra event
 * callback; encrypted and data slots are ignored.
 */
void tetraSpeech_traffic(const struct tetra_traffic *t);

/**
 * Play the speech of a timeslot from now on, dropping what is queued from
 * another: a priority call took over. Call from the receiver's thread, as
 * tetraSpeech_traffic().
 *
 * @param tn: timeslot, 1 to 4.
 */
void tetraSpeech_follow(uint8_t tn);

/**
 * Drop the speech queued, at once: the call was stopped (red). Call from
 * the receiver's thread.
 */
void tetraSpeech_drop(void);

#ifdef CONFIG_VP_SPEEX
/**
 * Speak a voice prompt, in any mode (UI thread, core/voicePrompts.c): this
 * thread takes its frames from vp_nextFrame() until there are no more.
 *
 * @param path: open to the speaker.
 */
void tetraSpeech_prompt(pathId path);

/** @return true until it is over. */
bool tetraSpeech_prompting(void);

/** Stop it, and wait until it has. */
void tetraSpeech_promptStop(void);
#endif

/**
 * Sound an alert on the speaker: three short beeps, over any speech. Call
 * from any thread.
 */
void tetraSpeech_alert(void);

/**
 * @return true while speech plays on the speaker (the green LED lit).
 */
bool tetraSpeech_playing(void);

/**
 * Speech statistics since boot, for test and remote control.
 *
 * @param frames: speech frames decoded (two per traffic slot).
 * @param bad: of which failed the CRC and were concealed.
 * @param otherTs: traffic slots ignored, from a timeslot not followed.
 */
void tetraSpeech_stats(uint32_t *frames, uint32_t *bad, uint32_t *otherTs);

/**
 * Speech playback statistics since boot, for test and remote control.
 *
 * @param played: speech frames played on the speaker.
 * @param busy: times the speaker path was refused (another path holds it).
 * @param noStream: times the output stream did not start.
 * @param noBuffer: times a burst ended because no output buffer came.
 * @param bursts: playback bursts begun.
 * @param streams: output streams started and synchronised; fewer than
 * bursts minus the refused and failed ones means playback is blocked
 * waiting for the output stream.
 */
void tetraSpeech_playStats(uint32_t *played, uint32_t *busy, uint32_t *noStream,
                           uint32_t *noBuffer, uint32_t *bursts,
                           uint32_t *streams);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_TETRA_SPEECH_H */
