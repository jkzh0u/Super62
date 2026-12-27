/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Where the channels saved on the radio are (core/memch.h), set from the GPS
 * in their edit page. A place is tagged with the channel's frequency: a slot
 * filled with another channel loses it.
 */

#ifndef PLACES_H
#define PLACES_H

#include <stdbool.h>
#include <stdint.h>
#include "core/memch.h"

#ifdef __cplusplus
extern "C" {
#endif

struct place {
    int32_t lat; /**< Millionths of a degree, north positive */
    int32_t lon; /**< East positive */
};

/** @return true if the slot's channel (on hz) has a place. */
bool places_get(uint16_t slot, uint32_t hz, struct place *out);

/**
 * Keep a slot's place, or forget it with NULL.
 *
 * @return 0, -1 if the write failed.
 */
int places_set(uint16_t slot, uint32_t hz, const struct place *p);

#ifdef __cplusplus
}
#endif

#endif /* PLACES_H */
