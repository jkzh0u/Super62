/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HEARD_H
#define HEARD_H

#include <stdbool.h>
#include <stdint.h>
#include "core/datatypes.h"
#include "core/cps.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The FM signals heard last, kept until the radio is switched off: one entry
 * for each frequency, the newest first. For the UI's thread only.
 */

/** Entries kept */
#define HEARD_MAX 7 /**< As many as fit on the main screen */
#define HEARD_RECEIVERS 2 /**< That can hear something at the same time */

struct heardEntry {
    uint32_t hz;
    char name[16]; /**< The channel's, empty in VFO mode */
    int16_t rssi;  /**< The strongest */
    uint32_t when; /**< When it ended, by getTick(), its low half */
};

/**
 * Tell what is received. To be called often.
 *
 * @param receiver: from 0.
 * @param open: the squelch is open.
 * @param hz: the frequency tuned.
 * @param name: the channel's name, or an empty string.
 */
void heard_update(unsigned receiver, bool open, uint32_t hz, const char *name,
                  rssi_t rssi, long long now);

/** @return an entry, 0 the newest; NULL past the last */
const struct heardEntry *heard_get(unsigned n);

#ifdef __cplusplus
}
#endif

#endif /* HEARD_H */
