/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MEMZONE_H
#define MEMZONE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/memch.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Zones made on the radio (CONFIG_MEMZONE): named groups of the saved
 * channels of core/memch.h, kept in flash. A channel can be in any number of
 * them. chlist_zoneCount() and the functions beside it give these where the
 * radio has no channel list, so memory mode and the scan use them as the
 * list's. For the UI thread only.
 */

#define MEMZONE_MAX 32
#define MEMZONE_NAME_LEN 15

/** The saved channel slots of a zone, a bit each */
struct memzoneSlots {
    uint8_t bits[(MEMCH_SLOTS + 7) / 8];
};

static inline bool memzone_bit(const struct memzoneSlots *s, uint16_t slot)
{
    return s->bits[slot / 8] & (1u << (slot % 8));
}

uint8_t memzone_count(void);

/** @return its name, good until two other zones are read; NULL if none */
const char *memzone_name(uint8_t zone);

bool memzone_slots(uint8_t zone, struct memzoneSlots *out);

/** How many saved channels are in it */
uint16_t memzone_size(uint8_t zone);

/** The slot of its i-th channel, -1 if none */
int memzone_slot(uint8_t zone, uint16_t i);

/** The zones a slot is in, a bit each */
uint32_t memzone_ofSlot(uint16_t slot);

/* These write the flash. 0, or -1 if that failed */

/** Change a zone, or add one: zone is then memzone_count() */
int memzone_write(uint8_t zone, const char *name,
                  const struct memzoneSlots *slots);

/** Delete a zone; those after it move up. Its channels stay */
int memzone_delete(uint8_t zone);

/** Put a slot in these zones and no others */
int memzone_setOfSlot(uint16_t slot, uint32_t zones);

#ifdef __cplusplus
}
#endif

#endif /* MEMZONE_H */
