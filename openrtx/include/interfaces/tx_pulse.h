/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TX_PULSE_H
#define TX_PULSE_H

#include <stdbool.h>
#include <stdint.h>
#include "protocols/DMR/DmrPulse.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Pulsed transmit (C62_DMR_TX_PULSED): keys the power amplifier on and off
 * at times set from the audio stream's buffer boundaries, from a thread
 * of its own that runs above the audio worker and the rtx thread. Only
 * while the radio is transmitting (radio_txPa).
 */

/** Start of a call: clears the statistics and what was scheduled. */
void txPulse_open(void);

/**
 * End of a call: nothing more is switched, once the switch in hand is done.
 * The transmitter is turned off by the caller (radio_disableRtx).
 */
void txPulse_close(void);

/**
 * Schedule one period's switches, from the radio stream's last buffer
 * boundary (the period's first sample at the DAC, plus the path's latency).
 * Call it after the period's buffer was handed over (outputStream_sync).
 *
 * @param t: the times (dmrPulse_times()), from the boundary.
 * @return false if the boundary is unknown or too old: nothing scheduled.
 */
bool txPulse_schedule(const struct dmrPulseTimes *t);

/** @return the audio path's reported latency, us, for the log. */
int32_t txPulse_latencyUs(void);

/** The call's switches so far (stable after txPulse_close()). */
void txPulse_stats(struct dmrPulseStats *s);

#ifdef __cplusplus
}
#endif

#endif /* TX_PULSE_H */
