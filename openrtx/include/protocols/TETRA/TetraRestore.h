/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TETRA_RESTORE_H
#define TETRA_RESTORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * For radios whose received audio reaches the processor through coupling
 * capacitors and the chip's own filter (CONFIG_TETRA_RESTORE, the RT-950
 * Pro): puts back the lows and the highs of the discriminator's output
 * before the TETRA demodulator, which finds nothing without them.
 *
 * The lows are those two high-passes cut (450 and 220 Hz, from the board's
 * parts). The highs differ from chip to chip and are not known: there are
 * TETRA_RESTORE_FILTERS filters for them, tried in turn until one decodes.
 * Nor is it known which way up the audio is: a signal that decodes nothing
 * is tried both ways.
 *
 * On the rtx thread only.
 */

#define TETRA_RESTORE_FILTERS 10

/**
 * Start again after a retune: the resting level is measured first, over 0.2
 * s. The filter stays.
 */
void tetraRestore_start(void);

/**
 * Correct a block, in place.
 *
 * @param samples: at 48 kHz.
 * @return false while the resting level is measured: the block is of no use.
 */
bool tetraRestore_process(int16_t *samples, size_t n);

/**
 * The same block for direct mode (TetraBurst.h), after the trunked receiver
 * had it: at the level of the bursts, not of the noise between them, which is
 * the louder. In place.
 */
void tetraRestore_forBursts(int16_t *samples, size_t n);

/** The gain of that receiver for it: radians per unit, integrated */
#define TETRA_RESTORE_BURST_GAIN 6.65e-5f

/**
 * After each block the demodulator had: moves on to the next filter when
 * this one leads nowhere.
 *
 * @param n: samples in the block.
 * @param decoded: blocks passed their checksum since the last call.
 * @param phaseError: the demodulator's, %.
 * @return true if the demodulator has to start afresh.
 */
bool tetraRestore_steer(size_t n, bool decoded, uint8_t phaseError);

/**
 * @return the filter in use, 0 to TETRA_RESTORE_FILTERS - 1, plus
 * TETRA_RESTORE_FILTERS when the audio is taken as upside down.
 */
uint8_t tetraRestore_filter(void);

/** Start with this filter, one that decoded before. */
void tetraRestore_setFilter(uint8_t filter);

/** @return true once the filter in use has decoded something. */
bool tetraRestore_found(void);

#ifdef __cplusplus
}
#endif

#endif /* TETRA_RESTORE_H */
