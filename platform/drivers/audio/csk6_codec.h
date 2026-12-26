/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CSK6_CODEC_H
#define CSK6_CODEC_H

#include <interfaces/audio.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * C62 audio through the CSK6 codec and DSP: one 48 kHz stereo stream each way,
 * microphone/speaker on the left and the BK4819 on the right. The device
 * configuration is a bool, true for capture.
 */
extern const struct audioDriver csk6_codec_audio_driver;

/**
 * Speaker boost from the settings (settings.spkBoost), read by the codec
 * once a frame. Defined by the board audio driver (audio_c62.c).
 *
 * @return 0, 1 or 2: the speaker audio times 1, 2 or 4.
 */
uint8_t audio_speakerBoost(void);

/**
 * Configure the codec and start the DSP audio worker.
 * @return zero on success, a negative error code on failure.
 */
int csk6codec_init(void);

/**
 * Where the last buffer boundary of the radio's output stream is at the
 * DAC (an estimate: the DSP FIFO's depth, then the track's reported
 * latency): that is the start of the next half of the buffer. Pulsed
 * transmit keys the amplifier from it (txpulse_c62.c).
 *
 * @param cycles: k_cycle_get_32() when the worker queued the boundary.
 * @param delayUs: from then to the boundary at the DAC, us.
 * @return false if no boundary has gone by yet.
 */
bool csk6codec_txBoundary(uint32_t *cycles, int32_t *delayUs);

/** @return the playback track's reported latency, us (for the log). */
int32_t csk6codec_txLatencyUs(void);

/** Cancel streams, join the worker and release DSP audio resources. */
void csk6codec_terminate(void);

/**
 * Enable or disable DSP audio for a board-selected route.
 * The caller handles GPIOs and radio AF muxing and ensures route compatibility.
 *
 * @param source: audio source.
 * @param sink: audio destination.
 * @param enabled: true to enable, false to disable and cancel its stream.
 */
void csk6codec_setRoute(enum AudioSource source, enum AudioSink sink,
                        bool enabled);

/**
 * Keep the microphone captured without a route to it, for its level (VOX).
 *
 * @param on: true to keep capturing.
 */
void csk6codec_setMicMonitor(bool on);

/**
 * The level of the microphone routed to the transmitter (FM).
 *
 * @param steps: of 3 dB, -4 to 4; 0 the usual level.
 */
void csk6codec_setFmMicGain(int8_t steps);

/**
 * @return the microphone level, 0 to 255: the peak of the last 10 ms,
 * falling over about 0.15 s. 0 while the microphone is not captured.
 */
uint8_t csk6codec_getMicLevel(void);

/**
 * Keep the received FM audio heard for instant replay (CONFIG_REPLAY).
 *
 * @param on: true while the channel is heard.
 */
void csk6codec_setRxRecord(bool on);

/**
 * Voice squelch (CONFIG_FM_VSC): while on, the received FM audio reaches the
 * speaker only while it sounds like speech (core/vsc.h). Off: all of it.
 *
 * @param on: true to gate the audio.
 */
void csk6codec_setVsc(bool on);

/**
 * @return rounds of the codec worker so far, about one a millisecond while
 * it runs (self test).
 */
uint32_t csk6codec_loops(void);

/**
 * @return the result of opening the DSP audio streams: 0, or an error.
 */
int csk6codec_initResult(void);

/**
 * The speaker's DSP FIFO since the last call, for the log.
 *
 * @param underruns: times found empty while playing, in all.
 * @param minQueuedMs: its lowest fill, ms.
 * @param maxGapMs: the longest time between two writes to it, ms.
 */
void csk6codec_speakerStats(uint32_t *underruns, uint32_t *minQueuedMs,
                            uint32_t *maxGapMs);

#ifdef __cplusplus
}
#endif

#endif /* CSK6_CODEC_H */
