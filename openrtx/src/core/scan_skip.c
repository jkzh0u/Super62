/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "core/nvmem_access.h"
#include "core/scan_skip.h"
#include "interfaces/delays.h"

/* The settings storage (eeep) and the id of the record in it */
#define STORE_INDEX 1
#define RECORD_ID 0x0004
#define RECORD_MAGIC 0x5c01
#define SAVE_DELAY_MS 5000
#define SAVE_RETRY_MS 60000

static struct {
    uint16_t magic;
    uint16_t count;
    uint32_t hash[SCAN_SKIP_MAX];
} __attribute__((packed)) record;

_Static_assert(sizeof(record) < 255, "too large for the settings storage");

static bool dirty;
static long long changedAt;

/** FNV-1a of what a channel is known by */
static uint32_t hashOf(const channel_t *ch)
{
    uint32_t h = 2166136261u;
    uint32_t hz = ch->rx_frequency;

    for (unsigned i = 0; i < sizeof(ch->name) && ch->name[i] != '\0'; i++)
        h = (h ^ (uint8_t)ch->name[i]) * 16777619u;
    for (unsigned i = 0; i < 4; i++)
        h = (h ^ ((hz >> (8 * i)) & 0xff)) * 16777619u;
    return (h ^ ch->mode) * 16777619u;
}

static int find(uint32_t h)
{
    for (unsigned i = 0; i < record.count; i++)
        if (record.hash[i] == h)
            return (int)i;
    return -1;
}

static void changed(void)
{
    dirty = true;
    changedAt = getTick();
}

void scanSkip_init(void)
{
    if (nvm_read(STORE_INDEX, 0, RECORD_ID, &record, sizeof(record)) < 0
        || record.magic != RECORD_MAGIC || record.count > SCAN_SKIP_MAX)
        memset(&record, 0, sizeof(record));
    record.magic = RECORD_MAGIC;
    dirty = false;
}

bool scanSkip_has(const channel_t *ch)
{
    return record.count != 0 && find(hashOf(ch)) >= 0;
}

int scanSkip_toggle(const channel_t *ch)
{
    uint32_t h = hashOf(ch);
    int i = find(h);

    if (i >= 0) {
        record.hash[i] = record.hash[--record.count];
        record.hash[record.count] = 0;
        changed();
        return 0;
    }
    if (record.count >= SCAN_SKIP_MAX)
        return -1;
    record.hash[record.count++] = h;
    changed();
    return 1;
}

uint8_t scanSkip_count(void)
{
    return (uint8_t)record.count;
}

void scanSkip_clear(void)
{
    if (record.count == 0)
        return;
    memset(record.hash, 0, sizeof(record.hash));
    record.count = 0;
    changed();
}

void scanSkip_task(void)
{
    long long now = getTick();

    if (!dirty || now - changedAt < SAVE_DELAY_MS)
        return;
    /* Clear before the write, not after: a toggle on the UI thread during
     * nvm_write() sets dirty again, and its change is saved next time round
     * instead of being lost under a late dirty = false. */
    dirty = false;
    if (nvm_write(STORE_INDEX, 0, RECORD_ID, &record, sizeof(record)) != 0)
    {
        dirty = true; /* Try again, but */
        /* not at once: the flash is not to be hammered */
        changedAt = now + SAVE_RETRY_MS - SAVE_DELAY_MS;
    }
}
