/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_DPMR_VOICE_H
#define OPENRTX_DPMR_VOICE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * What to do with a scrambled call's speech. The scrambler is NXDN's
 * (protocols/NXDN/NxdnCrypt.h), a 15-bit register seeded with the key, by
 * two open decoders (dsd-neo, DSD-FME): the ETSI standards have none, and it
 * was never checked on a real scrambled signal here.
 *
 * Only the key the user entered is used. A call without one is muted. One
 * whose speech still makes no sense with it, its pitch and gain jumping from
 * frame to frame as noise does, is muted too: another key, or another
 * scrambler.
 */

enum dpmrKeyState {
    DPMR_KEY_UNUSED = 0, /**< The speech is in the clear */
    DPMR_KEY_OK,         /**< Descrambled with the user's key */
    DPMR_KEY_NONE,       /**< Scrambled, no key entered: muted */
    DPMR_KEY_WRONG,      /**< Not speech with the key entered: muted */
};

#define DPMR_VOICE_WINDOW 48 /**< Voice frames judged, 960 ms */

struct dpmrVoice {
    uint16_t key; /**< The key they were descrambled with */
    uint8_t steps[DPMR_VOICE_WINDOW]; /**< Jump from the frame before */
    uint8_t at, count;
    int8_t gain, pitch; /**< Of the last frame, -1: none */
    bool wrong;
};

/**
 * An AMBE+2 frame's first code word, a Golay(24,12) word.
 *
 * @param bits: the frame's 72 bits as sent.
 * @param data: its 12 data bits, written if 3 errors at most.
 * @return its bit errors, 4 for more than can be corrected: near none on a
 * readable signal, 3 or 4 for the bits of another vocoder.
 */
unsigned dpmrVoice_firstWord(const uint8_t *bits, uint16_t *data);

/** Start over (mode start) */
void dpmrVoice_init(struct dpmrVoice *v);

/**
 * Whether to play a payload frame of scrambled speech.
 *
 * What was judged of a key stays from one call to the next, so that a wrong
 * one does not sound again at the start of each.
 *
 * @param bits: its DPMR_TCH_FRAMES voice frames of 72 bits.
 * @param key: the user's key for the channel, 1 to 32767; 0 for none.
 * @param pos: the first frame's place in the superframe, 0 to 12.
 */
enum dpmrKeyState dpmrVoice_scrambled(struct dpmrVoice *v, const uint8_t *bits,
                                      uint16_t key, uint8_t pos);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_DPMR_VOICE_H */
