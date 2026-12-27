/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * core/places.h and core/satstore.h in two banks of a flash each, for the
 * file that sets up a radio's nonvolatile memory to include, once. It
 * defines first:
 *
 *   eflash                a struct nvmDevice
 *   PLACES_BANK0          address of the first bank of places; the second
 *                         follows it
 *   SATS_BANK0            the same for the satellites
 *
 * Each bank is 4 KB, one erase block. A change writes the other bank, its
 * header last: a loss of power leaves the old one. Nothing is kept in RAM.
 */

#ifndef PLACES_FLASH_H
#define PLACES_FLASH_H

#include "core/places.h"
#include "core/satpass.h"
#include "core/satstore.h"

#define PLACES_BANK_SIZE 4096u
#define SATS_BANK_SIZE 4096u
#define PLACES_MAGIC 0x43414c50u /* "PLAC" */
/* Records copied at a time, on the stack */
#define PLACES_CHUNK 16

struct placeRecord {
    uint32_t hz; /* 0: none */
    struct place at;
};

struct placesHeader {
    uint32_t magic;
    uint32_t seq;
    uint32_t crc; /* Of all records */
};

BUILD_ASSERT(sizeof(struct placesHeader)
                     + MEMCH_SLOTS * sizeof(struct placeRecord)
                 <= PLACES_BANK_SIZE,
             "places larger than a bank");
BUILD_ASSERT(SATS_BLOCK_MAX <= SATS_BANK_SIZE, "satellites over a bank");

static uint32_t placesSum(uint32_t sum, const void *p, size_t n)
{
    return ((sum << 3) | (sum >> 29)) ^ chlist_crc32(p, n);
}

static uint32_t placesAt(unsigned bank, unsigned slot)
{
    return PLACES_BANK0 + bank * PLACES_BANK_SIZE
         + sizeof(struct placesHeader) + slot * sizeof(struct placeRecord);
}

/** Which bank holds the places, -1 if neither is whole. */
static int placesBank(uint32_t *seq)
{
    int best = -1;
    uint32_t bestSeq = 0;
    for (unsigned b = 0; b < 2; b++) {
        struct placesHeader h;
        if (nvm_devRead(&eflash, PLACES_BANK0 + b * PLACES_BANK_SIZE, &h,
                        sizeof(h)) < 0
            || h.magic != PLACES_MAGIC
            || (best >= 0 && (int32_t)(h.seq - bestSeq) <= 0))
            continue;
        uint32_t sum = 0;
        bool ok = true;
        for (unsigned i = 0; ok && i < MEMCH_SLOTS; i += PLACES_CHUNK) {
            struct placeRecord r[PLACES_CHUNK];
            const unsigned n = MEMCH_SLOTS - i < PLACES_CHUNK
                                 ? MEMCH_SLOTS - i
                                 : PLACES_CHUNK;
            ok = nvm_devRead(&eflash, placesAt(b, i), r, n * sizeof(r[0]))
                 >= 0;
            sum = placesSum(sum, r, n * sizeof(r[0]));
        }
        if (ok && sum == h.crc) {
            best = (int)b;
            bestSeq = h.seq;
        }
    }
    if (seq != NULL)
        *seq = bestSeq;
    return best;
}

/* Which bank is whole is looked at once and kept: a list reads 200 slots */
static int8_t placesUsed = -2;

bool places_get(uint16_t slot, uint32_t hz, struct place *out)
{
    if (placesUsed == -2)
        placesUsed = (int8_t)placesBank(NULL);
    struct placeRecord r;
    if (placesUsed < 0 || slot >= MEMCH_SLOTS || hz == 0
        || nvm_devRead(&eflash, placesAt((unsigned)placesUsed, slot), &r,
                       sizeof(r))
               < 0
        || r.hz != hz)
        return false;
    *out = r.at;
    return true;
}

int places_set(uint16_t slot, uint32_t hz, const struct place *p)
{
    if (slot >= MEMCH_SLOTS)
        return -1;
    uint32_t seq;
    const int from = placesBank(&seq);
    const unsigned to = from == 0 ? 1 : 0;
    const uint32_t base = PLACES_BANK0 + to * PLACES_BANK_SIZE;

    if (p == NULL) {
        struct placeRecord old;
        if (from < 0
            || (nvm_devRead(&eflash, placesAt((unsigned)from, slot), &old,
                            sizeof(old))
                    >= 0
                && old.hz == 0))
            return 0; /* Nothing to forget: spare the flash */
    }

    if (nvm_devErase(&eflash, base, PLACES_BANK_SIZE) < 0)
        return -1;
    uint32_t sum = 0;
    for (unsigned i = 0; i < MEMCH_SLOTS; i += PLACES_CHUNK) {
        struct placeRecord r[PLACES_CHUNK];
        const unsigned n = MEMCH_SLOTS - i < PLACES_CHUNK ? MEMCH_SLOTS - i
                                                          : PLACES_CHUNK;
        memset(r, 0, sizeof(r));
        if (from >= 0
            && nvm_devRead(&eflash, placesAt((unsigned)from, i), r,
                           n * sizeof(r[0]))
                   < 0)
            return -1;
        if (slot >= i && slot < i + n) {
            memset(&r[slot - i], 0, sizeof(r[0]));
            if (p != NULL) {
                r[slot - i].hz = hz;
                r[slot - i].at = *p;
            }
        }
        sum = placesSum(sum, r, n * sizeof(r[0]));
        if (nvm_devWrite(&eflash, placesAt(to, i), r, n * sizeof(r[0])) < 0)
            return -1;
    }
    const struct placesHeader h = { PLACES_MAGIC, seq + 1, sum };
    if (nvm_devWrite(&eflash, base, &h, sizeof(h)) < 0)
        return -1;
    placesUsed = (int8_t)to;
    return 0;
}

/* ---- The satellites ---- */

/*
 * The header is written last: a copy with one is whole, and reading it checks
 * the CRC as well.
 */
static bool satsHeaderAt(unsigned bank, struct satsHeader *h)
{
    return nvm_devRead(&eflash, SATS_BANK0 + bank * SATS_BANK_SIZE, h,
                       sizeof(*h))
               >= 0
        && memcmp(h->magic, "SATS", 4) == 0 && h->size <= SATS_BLOCK_MAX;
}

/** The newer copy, -1 without any */
static int satsBank(uint32_t *seq)
{
    int best = -1;
    for (unsigned b = 0; b < 2; b++) {
        struct satsHeader h;
        if (satsHeaderAt(b, &h) && (best < 0 || (int32_t)(h.seq - *seq) > 0)) {
            best = (int)b;
            *seq = h.seq;
        }
    }
    return best;
}

int sats_store(const void *block, size_t len)
{
    if (sats_check(block, len) == 0)
        return -1;
    struct satsHeader h;
    memcpy(&h, block, sizeof(h));
    uint32_t seq = 0;
    const int from = satsBank(&seq);
    const uint32_t base = SATS_BANK0 + (from == 0 ? SATS_BANK_SIZE : 0);
    h.seq = seq + 1;
    if (nvm_devErase(&eflash, base, SATS_BANK_SIZE) < 0
        || nvm_devWrite(&eflash, base + sizeof(h),
                        (const uint8_t *)block + sizeof(h), h.size - sizeof(h))
               < 0
        || nvm_devWrite(&eflash, base, &h, sizeof(h)) < 0)
        return -1;
    return 0;
}

size_t sats_load(void *block, size_t max)
{
    uint32_t seq = 0;
    const int newer = satsBank(&seq);
    for (unsigned i = 0; newer >= 0 && i < 2; i++) {
        const unsigned b = (unsigned)newer ^ i;
        struct satsHeader h;
        if (satsHeaderAt(b, &h) && h.size <= max
            && nvm_devRead(&eflash, SATS_BANK0 + b * SATS_BANK_SIZE, block,
                           h.size)
                   >= 0
            && sats_check(block, h.size) != 0)
            return h.size;
    }
    return 0;
}

#endif /* PLACES_FLASH_H */
