/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The zones made on the radio (core/memzone.h) in two banks of a flash, for
 * the file that sets up a radio's nonvolatile memory to include, once, after
 * memch_flash.h. It defines first:
 *
 *   eflash            the flash, a struct nvmDevice
 *   MEMZONE_BANK0     address of the first bank; the second follows it
 *   MEMZONE_BANK_SIZE bytes of a bank, whole erase blocks
 *   MEMZONE_MAGIC
 *
 * and calls memzoneLoad() at power on. A change copies the zones to the
 * other bank one by one, its header last: only a few are ever in RAM.
 */

#ifndef MEMZONE_FLASH_H
#define MEMZONE_FLASH_H

#include "core/memzone.h"

struct memzoneRecord {
    char name[MEMZONE_NAME_LEN + 1];
    struct memzoneSlots in;
    uint8_t reserved[7];
} __attribute__((packed));

struct memzoneHeader {
    uint32_t magic;
    uint32_t seq;
    uint32_t count;
    uint32_t crc; /* memzoneSum() of each zone in turn */
};

BUILD_ASSERT(sizeof(struct memzoneRecord) == 48, "a zone's size in flash");
BUILD_ASSERT(sizeof(struct memzoneHeader)
                     + MEMZONE_MAX * sizeof(struct memzoneRecord)
                 <= MEMZONE_BANK_SIZE,
             "zones larger than a bank");

static uint32_t zoneSeq;
static uint8_t zoneBank = 1; /* The one in use: the first write goes to 0 */
static uint8_t zoneCount;

/* The zones read last: the main screen shows up to three */
static struct {
    uint8_t zone; /* + 1, 0 for none */
    uint8_t age;
    char name[MEMZONE_NAME_LEN + 1];
    struct memzoneSlots in;
} zoneCache[3];

static uint32_t memzoneAt(uint8_t bank, uint8_t zone)
{
    return MEMZONE_BANK0 + (uint32_t)bank * MEMZONE_BANK_SIZE
         + sizeof(struct memzoneHeader)
         + (uint32_t)zone * sizeof(struct memzoneRecord);
}

static uint32_t memzoneSum(uint32_t sum, const struct memzoneRecord *r)
{
    return ((sum << 1) | (sum >> 31)) ^ chlist_crc32(r, sizeof(*r));
}

static void memzoneLoad(void)
{
    bool found = false;
    for (uint8_t b = 0; b < 2; b++) {
        struct memzoneHeader h;
        if (nvm_devRead(&eflash, MEMZONE_BANK0 + b * MEMZONE_BANK_SIZE, &h,
                        sizeof(h)) < 0
            || h.magic != MEMZONE_MAGIC || h.count > MEMZONE_MAX
            || (found && (int32_t)(h.seq - zoneSeq) <= 0))
            continue;
        uint32_t sum = 0;
        bool ok = true;
        for (uint8_t z = 0; z < h.count && ok; z++) {
            struct memzoneRecord r;
            ok = nvm_devRead(&eflash, memzoneAt(b, z), &r, sizeof(r)) >= 0;
            sum = memzoneSum(sum, &r);
        }
        if (!ok || sum != h.crc)
            continue;
        found = true;
        zoneSeq = h.seq;
        zoneBank = b;
        zoneCount = (uint8_t)h.count;
    }
}

/** Which of the cache has a zone, read into it if need be; -1 if none */
static int memzoneGet(uint8_t zone)
{
    if (zone >= zoneCount)
        return -1;
    int at = -1, oldest = 0;
    for (int i = 0; i < 3; i++) {
        if (zoneCache[i].zone == zone + 1)
            at = i;
        if (zoneCache[i].age < 255)
            zoneCache[i].age++;
        if (zoneCache[i].age > zoneCache[oldest].age)
            oldest = i;
    }
    if (at < 0) {
        struct memzoneRecord r;
        if (nvm_devRead(&eflash, memzoneAt(zoneBank, zone), &r, sizeof(r)) < 0)
            return -1;
        at = oldest;
        zoneCache[at].zone = (uint8_t)(zone + 1);
        memcpy(zoneCache[at].name, r.name, sizeof(r.name));
        zoneCache[at].name[MEMZONE_NAME_LEN] = '\0';
        zoneCache[at].in = r.in;
    }
    zoneCache[at].age = 0;
    return at;
}

/** A change to the zones, as they are copied */
struct memzoneChange {
    int put; /* This one is new, or put instead; -1 for none */
    const struct memzoneRecord *record;
    int drop;          /* This one is left out; -1 for none */
    int slot;          /* This slot is in zones only; -1 for none */
    uint32_t zones;
};

static int memzoneStore(const struct memzoneChange *c)
{
    const uint8_t bank = zoneBank ^ 1;
    const uint32_t base = MEMZONE_BANK0 + (uint32_t)bank * MEMZONE_BANK_SIZE;
    struct memzoneHeader h = { MEMZONE_MAGIC, zoneSeq + 1, 0, 0 };

    if (nvm_devErase(&eflash, base, MEMZONE_BANK_SIZE) < 0)
        return -1;
    const int last = c->put >= zoneCount ? c->put + 1 : zoneCount;
    for (int z = 0; z < last; z++) {
        struct memzoneRecord r;
        if (z == c->drop)
            continue;
        if (z == c->put)
            r = *c->record;
        else if (nvm_devRead(&eflash, memzoneAt(zoneBank, (uint8_t)z), &r,
                             sizeof(r)) < 0)
            return -1;
        if (c->slot >= 0) {
            const uint8_t bit = (uint8_t)(1u << (c->slot % 8));
            r.in.bits[c->slot / 8] &= (uint8_t)~bit;
            if (c->zones & (1ul << z))
                r.in.bits[c->slot / 8] |= bit;
        }
        if (nvm_devWrite(&eflash, memzoneAt(bank, (uint8_t)h.count), &r,
                         sizeof(r)) < 0)
            return -1;
        h.crc = memzoneSum(h.crc, &r);
        h.count++;
    }
    if (nvm_devWrite(&eflash, base, &h, sizeof(h)) < 0)
        return -1;
    zoneSeq = h.seq;
    zoneBank = bank;
    zoneCount = (uint8_t)h.count;
    memset(zoneCache, 0, sizeof(zoneCache));
    return 0;
}

uint8_t memzone_count(void)
{
    return zoneCount;
}

const char *memzone_name(uint8_t zone)
{
    const int at = memzoneGet(zone);
    return at < 0 ? NULL : zoneCache[at].name;
}

bool memzone_slots(uint8_t zone, struct memzoneSlots *out)
{
    const int at = memzoneGet(zone);
    if (at < 0)
        return false;
    *out = zoneCache[at].in;
    return true;
}

uint16_t memzone_size(uint8_t zone)
{
    const int at = memzoneGet(zone);
    uint16_t n = 0;
    for (uint16_t s = 0; at >= 0 && s < MEMCH_SLOTS; s++)
        n += (memzone_bit(&zoneCache[at].in, s) && memch_used(s)) ? 1 : 0;
    return n;
}

int memzone_slot(uint8_t zone, uint16_t i)
{
    const int at = memzoneGet(zone);
    for (uint16_t s = 0; at >= 0 && s < MEMCH_SLOTS; s++)
        if (memzone_bit(&zoneCache[at].in, s) && memch_used(s) && i-- == 0)
            return s;
    return -1;
}

uint32_t memzone_ofSlot(uint16_t slot)
{
    uint32_t zones = 0;
    for (uint8_t z = 0; z < zoneCount && slot < MEMCH_SLOTS; z++) {
        const int at = memzoneGet(z);
        if (at >= 0 && memzone_bit(&zoneCache[at].in, slot))
            zones |= 1ul << z;
    }
    return zones;
}

int memzone_write(uint8_t zone, const char *name,
                  const struct memzoneSlots *slots)
{
    if (zone > zoneCount || zone >= MEMZONE_MAX)
        return -1;
    struct memzoneRecord r;
    memset(&r, 0, sizeof(r));
    strncpy(r.name, name, MEMZONE_NAME_LEN);
    r.in = *slots;
    const struct memzoneChange c = { zone, &r, -1, -1, 0 };
    return memzoneStore(&c);
}

int memzone_delete(uint8_t zone)
{
    if (zone >= zoneCount)
        return -1;
    const struct memzoneChange c = { -1, NULL, zone, -1, 0 };
    return memzoneStore(&c);
}

int memzone_setOfSlot(uint16_t slot, uint32_t zones)
{
    if (slot >= MEMCH_SLOTS)
        return -1;
    if (memzone_ofSlot(slot) == zones)
        return 0;
    const struct memzoneChange c = { -1, NULL, -1, slot, zones };
    return memzoneStore(&c);
}

#endif /* MEMZONE_FLASH_H */
