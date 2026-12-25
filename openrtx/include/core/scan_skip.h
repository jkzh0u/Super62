/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCAN_SKIP_H
#define SCAN_SKIP_H

#include <stdbool.h>
#include <stdint.h>
#include "core/cps.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Memory channels the scan passes over, kept over a restart. A channel is
 * known by its name, frequency and mode, so it stays skipped when the list
 * changes around it. The lookups and scanSkip_toggle() run on the UI thread;
 * scanSkip_task() is called from state_task() on the main thread. They share
 * no lock, so the task clears its dirty flag before writing, not after.
 */

/** Channels that can be skipped (a record of the settings storage) */
#define SCAN_SKIP_MAX 48

void scanSkip_init(void);

/** @return true if the scan passes over this channel. */
bool scanSkip_has(const channel_t *ch);

/**
 * Skip a channel, or scan it again.
 *
 * @return 1 skipped now, 0 scanned again, -1 the list is full.
 */
int scanSkip_toggle(const channel_t *ch);

uint8_t scanSkip_count(void);

/** Scan every channel again. */
void scanSkip_clear(void);

/** Store the changes, a few seconds after the last one. */
void scanSkip_task(void);

#ifdef __cplusplus
}
#endif

#endif /* SCAN_SKIP_H */
