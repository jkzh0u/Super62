/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TONE_SCAN_H
#define TONE_SCAN_H

#include <stdbool.h>
#include <stdint.h>
#include "core/datatypes.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * FM tone scan: decides, from the readings of the radio chip's CTCSS and
 * DCS scanner, which tone or code a station sends. No hardware here: the
 * rtx thread (core/fast_copy.c) feeds the signal strength and the readings.
 *
 * - A reading counts only while the carrier squelch is open; a signal lost
 *   for longer than a short fade starts over (it may be another station).
 * - CTCSS: 4 of the last 5 readings on the same standard tone, each within
 *   0.7 % of it. The closest standard tones are 1.4 % apart, so a value never
 *   fits two. 4 of 5 that agree with each other but fit no standard tone
 *   are given as measured.
 * - DCS: 3 of the last 5 readings the same code. The scanner reads the 23-bit
 *   codeword from any bit on, so dcsDecode() (core/utils.h) tries every
 *   rotation. Rotated and inverted, each standard code is also exactly one
 *   other standard code (023 normal is 047 inverted, bit for bit on air):
 *   the tie always goes to the normal one, as the two cannot be told apart.
 */

/** CTCSS: how far from a standard tone still is that tone, per mille */
#define TONE_SCAN_TOLERANCE 7
/** How far apart readings of the same non-standard tone may be, per mille */
#define TONE_SCAN_SPREAD 4
/** Readings kept, and how many must agree */
#define TONE_SCAN_READINGS 5
#define TONE_SCAN_AGREE_CTCSS 4
#define TONE_SCAN_AGREE_DCS 3
/** A signal there this long with nothing found: no tone, ms */
#define TONE_SCAN_LISTEN_MS 8000
/** No signal at all for this long: given up, ms */
#define TONE_SCAN_WAIT_MS 60000
/** A signal gone for less than this is a fade, ms */
#define TONE_SCAN_FADE_MS 500

enum toneScanPhase {
    TONE_SCAN_WAITING = 0, /**< Waiting for a signal */
    TONE_SCAN_LISTENING,   /**< A signal, reading its tone */
    TONE_SCAN_CTCSS,       /**< Done: a standard tone, ctcss_tone[index] */
    TONE_SCAN_DCS,         /**< Done: a standard code, dcs_code[index] */
    TONE_SCAN_ODD,         /**< Done: a tone in no list, tone in 0.1 Hz */
    TONE_SCAN_NO_TONE,     /**< Done: a signal without a tone */
    TONE_SCAN_NO_SIGNAL,   /**< Done: nothing heard */
};

struct toneScanResult {
    enum toneScanPhase phase;
    uint8_t index;   /**< In ctcss_tone[] or dcs_code[] */
    uint16_t tone;   /**< CTCSS and odd tones: as measured, tenths of Hz */
    uint8_t percent; /**< Listening: of the time given to it, 0 to 100 */
    rssi_t rssi;     /**< Signal strength, dBm */
};

struct toneScan {
    struct toneScanResult r;
    rssi_t squelch;         /**< dBm */
    bool open;              /**< Above the squelch now */
    long long since;        /**< Waiting or listening since */
    long long heard;        /**< Last time above the squelch */
    uint16_t vote[TONE_SCAN_READINGS]; /**< rtx encoding (core/cps.h) */
    uint8_t votes;
};

/** @return true once there is a result: nothing more to feed. */
static inline bool toneScan_done(const struct toneScan *t)
{
    return t->r.phase >= TONE_SCAN_CTCSS;
}

/**
 * Start a scan.
 *
 * @param sqlLevel: the squelch setting, 0 to 15. 0 (always open) would hear
 * a signal in the noise: the default level, 4, is used then.
 * @param now: tick, ms.
 */
void toneScan_init(struct toneScan *t, uint8_t sqlLevel, long long now);

/**
 * The signal strength, often.
 *
 * @return true when a signal just came: the scanner should start afresh.
 */
bool toneScan_rssi(struct toneScan *t, rssi_t rssi, long long now);

/**
 * One reading of the scanner: a CTCSS tone, a DCS codeword or both, taken
 * since the last one.
 *
 * @param ctcss: tenths of Hz, 0 for none.
 * @param dcsValid: codeword is one.
 * @param codeword: 23 bits, from any bit on.
 */
void toneScan_reading(struct toneScan *t, uint16_t ctcss, bool dcsValid,
                      uint32_t codeword);

/**
 * The standard tone a measured one is.
 *
 * @param tone: tenths of Hz.
 * @return its index in ctcss_tone[], -1 if it is none of them.
 */
int toneScan_ctcssIndex(uint16_t tone);

/**
 * The other name of a DCS code: the code that, inverted, is the same signal
 * as this one normal (047 for 023).
 *
 * @param code: a code of dcs_code[].
 * @return the other code, or -1 if there is none in the list.
 */
int toneScan_dcsAlias(uint16_t code);

#ifdef __cplusplus
}
#endif

#endif /* TONE_SCAN_H */
