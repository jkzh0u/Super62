/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Retevis C62: the channel list edited on the radio, in two banks of
 * channel_edit_partition (see chlist_store_c62.h). The image is streamed
 * into the flash a 256-byte page at a time, as the call store does
 * (nvmem_c62.c): the firmware executes in place from the same SPI flash,
 * so a short pause after each erase and page lets real-time receive go on.
 */

#include <stdint.h>
#include <string.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/kernel.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/printk.h>
#include "core/chlist.h"
#include "core/chlist_edit.h"
#include "drivers/NVM/chlist_store_c62.h"
#include "drivers/NVM/flash_guard_c62.h"

#define BANKS 2
#define BANK_SIZE 0x10000u
#define PAGE 256u
#define SECTOR 4096u
#define IMAGE_AT PAGE
#define MAGIC 0x4548434fu /* "OCHE" */
#define VERSION 1
#define ERASE_PAUSE_MS 20
#define PAGE_PAUSE_MS 2
/* Where the banks were before: read, never erased or written */
#define OLD_OFFSET 0x380000u

BUILD_ASSERT(FIXED_PARTITION_SIZE(channel_edit_partition) >= BANKS * BANK_SIZE,
             "two banks do not fit channel_edit_partition");
BUILD_ASSERT(CHE_IMAGE_MAX == BANK_SIZE - IMAGE_AT, "bank size");
BUILD_ASSERT(FIXED_PARTITION_OFFSET(channel_edit_partition)
                     + FIXED_PARTITION_SIZE(channel_edit_partition)
                 <= C62_FLASH_WRITE_END,
             "channel edit partition reaches the factory data");

#define EDIT_OFFSET FIXED_PARTITION_OFFSET(channel_edit_partition)
#define LIST_OFFSET FIXED_PARTITION_OFFSET(channel_list_partition)
#define LIST_SIZE FIXED_PARTITION_SIZE(channel_list_partition)
#define XIP(off) ((const uint8_t *)(DT_REG_ADDR(DT_NODELABEL(flash0)) + (off)))

/* A bank's header, at its start */
struct bankHeader {
    uint32_t magic;
    uint16_t version;
    uint16_t size;
    uint32_t seq;      /* Higher is newer, 0 and 0xffffffff are not */
    uint32_t imageLen; /* 0: none, the flashed list was restored */
    uint32_t imageCrc;
    uint32_t baseCrc;  /* Of the flashed list the image was made from */
    uint32_t crc;      /* Of the fields before it */
} __attribute__((packed));

static bool inUse;
static int usedBank = -1; /* Of the partition, -1: none or an old one */

static const struct device *dev(void)
{
    return FIXED_PARTITION_DEVICE(channel_edit_partition);
}

static uint32_t crcStep(uint32_t crc, const uint8_t *p, size_t len)
{
    while (len--) {
        crc ^= *p++;
        for (int b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return crc;
}

/** The flashed list as it is now: its whole partition */
static uint32_t flashedCrc(void)
{
    return chlist_crc32(XIP(LIST_OFFSET), LIST_SIZE);
}

/** A bank's header at a flash offset, false if it holds none */
static bool headerAt(uint32_t off, struct bankHeader *h)
{
    memcpy(h, XIP(off), sizeof(*h));
    return h->magic == MAGIC && h->version == VERSION
        && h->size == sizeof(*h) && h->seq != 0 && h->seq != 0xffffffffu
        && h->imageLen <= CHE_IMAGE_MAX
        && h->crc == chlist_crc32(h, sizeof(*h) - sizeof(h->crc));
}

/** A bank's header, false if it holds none */
static bool readHeader(unsigned bank, struct bankHeader *h)
{
    return headerAt(EDIT_OFFSET + bank * BANK_SIZE, h);
}

/* Every erase and write of the banks goes through these two */
static int eraseAt(uint32_t off, size_t len)
{
    if (!c62Flash_writable(off, len))
        return -1;
    return flash_erase(dev(), off, len);
}

static int writeAt(uint32_t off, const void *data, size_t len)
{
    if (!c62Flash_writable(off, len))
        return -1;
    return flash_write(dev(), off, data, len);
}

int chlistStore_find(const void **image, size_t *len)
{
    struct bankHeader h[BANKS];
    bool ok[BANKS];

    inUse = false;
    usedBank = -1;
    for (unsigned b = 0; b < BANKS; b++)
        ok[b] = readHeader(b, &h[b]);

    /* Nothing was ever stored here: the edits of an older firmware */
    uint32_t at = EDIT_OFFSET;
    if (!ok[0] && !ok[1]) {
        at = OLD_OFFSET;
        for (unsigned b = 0; b < BANKS; b++)
            ok[b] = headerAt(at + b * BANK_SIZE, &h[b]) && h[b].imageLen > 0;
    }

    /* Newest first: a bank that fails its CRC leaves the one before */
    int order[BANKS] = { 0, 1 };
    if (ok[0] && ok[1] && h[1].seq > h[0].seq) {
        order[0] = 1;
        order[1] = 0;
    }
    uint32_t base = 0;
    for (int i = 0; i < BANKS; i++) {
        unsigned b = (unsigned)order[i];
        if (!ok[b])
            continue;
        if (h[b].imageLen == 0)
            return -1; /* The flashed list was restored */
        const uint8_t *img = XIP(at + b * BANK_SIZE + IMAGE_AT);
        if (chlist_crc32(img, h[b].imageLen) != h[b].imageCrc) {
            printk("Channel edit: bank %u damaged\n", b);
            continue;
        }
        if (base == 0)
            base = flashedCrc();
        if (h[b].baseCrc != base) {
            printk("Channel edit: flashed list changed, edited copy ignored\n");
            return -2;
        }
        *image = img;
        *len = h[b].imageLen;
        inUse = true;
        usedBank = (at == EDIT_OFFSET) ? (int)b : -1;
        printk("Channel edit: bank %u at 0x%x, sequence %u\n", b,
               (unsigned)at, (unsigned)h[b].seq);
        return 0;
    }
    return -1;
}

void chlistStore_rejected(void)
{
    inUse = false;
}

bool che_isEdited(void)
{
    return inUse;
}

/*
 * The CSK6's own reboot (csk/soc/arm/csk6/soc.c): boot pins high, the flash
 * out of 4-byte addressing, the peripherals reset too, then the core. A bare
 * NVIC_SystemReset() only resets the core: the radio stayed on "Saved,
 * restarting" with the screen frozen.
 */
extern void sys_arch_reboot(int type);

void che_restart(void)
{
    sys_arch_reboot(0);
}

/** The bank to write and the sequence number for it */
static void plan(unsigned *bank, uint32_t *seq)
{
    struct bankHeader h[BANKS];
    bool ok[BANKS];

    for (unsigned b = 0; b < BANKS; b++)
        ok[b] = readHeader(b, &h[b]);
    if (!ok[0] && !ok[1]) {
        *bank = 0;
        *seq = 1;
    } else if (ok[0] && (!ok[1] || h[0].seq > h[1].seq)) {
        *bank = 1;
        *seq = h[0].seq + 1;
    } else {
        *bank = 0;
        *seq = h[1].seq + 1;
    }
}

struct writer {
    uint32_t at;       /* Flash offset of the page being filled */
    uint32_t fill;
    uint32_t total;
    uint8_t page[PAGE];
    int err;
};

static int flushPage(struct writer *w)
{
    memset(w->page + w->fill, 0xff, PAGE - w->fill);
    int r = writeAt(w->at, w->page, PAGE);
    w->at += PAGE;
    w->fill = 0;
    k_msleep(PAGE_PAUSE_MS);
    return r;
}

static int put(void *ctx, const void *data, size_t len)
{
    struct writer *w = ctx;
    const uint8_t *p = data;

    while (len > 0 && w->err == 0) {
        size_t n = MIN(len, PAGE - w->fill);
        memcpy(w->page + w->fill, p, n);
        w->fill += (uint32_t)n;
        w->total += (uint32_t)n;
        p += n;
        len -= n;
        if (w->fill == PAGE)
            w->err = flushPage(w);
    }
    return w->err;
}

/** A bank's header page, written last: the bank is valid from then on */
static int writeHeader(uint32_t off, uint32_t seq, uint32_t len, uint32_t crc)
{
    uint8_t buf[PAGE];
    struct bankHeader h = {
        .magic = MAGIC,
        .version = VERSION,
        .size = sizeof(h),
        .seq = seq,
        .imageLen = len,
        .imageCrc = crc,
        .baseCrc = flashedCrc(),
    };
    h.crc = chlist_crc32(&h, sizeof(h) - sizeof(h.crc));
    memset(buf, 0xff, sizeof(buf));
    memcpy(buf, &h, sizeof(h));
    return writeAt(off, buf, PAGE);
}

int che_save(void)
{
    int size = che_write(NULL, NULL);
    if (size < 0)
        return size;

    unsigned bank;
    uint32_t seq;
    plan(&bank, &seq);
    uint32_t off = EDIT_OFFSET + bank * BANK_SIZE;

    for (uint32_t s = 0; s < BANK_SIZE; s += SECTOR) {
        if (eraseAt(off + s, SECTOR) != 0)
            return -4;
        k_msleep(ERASE_PAUSE_MS);
    }

    static struct writer w;
    memset(&w, 0, sizeof(w));
    w.at = off + IMAGE_AT;
    int r = che_write(put, &w);
    if (r < 0)
        return (r == -2) ? -4 : r;
    if (w.err != 0)
        return -4;
    if (w.fill > 0 && flushPage(&w) != 0)
        return -4;

    /* Read it back (not through the memory map, which may still hold the
     * erased bytes) */
    uint32_t crc = 0xffffffffu;
    uint8_t buf[PAGE];
    for (uint32_t i = 0; i < (uint32_t)size; i += PAGE) {
        size_t n = MIN(PAGE, (uint32_t)size - i);
        if (flash_read(dev(), off + IMAGE_AT + i, buf, n) != 0)
            return -4;
        crc = crcStep(crc, buf, n);
    }
    crc = ~crc;

    if (writeHeader(off, seq, (uint32_t)size, crc) != 0)
        return -4;
    printk("Channel edit: saved to bank %u, %d bytes, sequence %u\n", bank,
           size, (unsigned)seq);
    return 0;
}

int che_restore(void)
{
    uint8_t zero[PAGE];
    unsigned bank;
    uint32_t seq;

    /* First a header with no image: it keeps the old location's edits from
     * coming back. In the bank not in use, so that the image in use stays
     * readable until the restart that follows */
    plan(&bank, &seq);
    if (usedBank >= 0)
        bank = (unsigned)usedBank ^ 1u;
    uint32_t off = EDIT_OFFSET + bank * BANK_SIZE;
    if (eraseAt(off, SECTOR) != 0)
        return -4;
    k_msleep(ERASE_PAUSE_MS);
    if (writeHeader(off, seq, 0, 0) != 0)
        return -4;
    k_msleep(PAGE_PAUSE_MS);

    /* Then the other bank is made empty, with a header page of zeros: no
     * erase */
    memset(zero, 0, sizeof(zero));
    struct bankHeader h;
    if (readHeader(bank ^ 1u, &h)) {
        if (writeAt(EDIT_OFFSET + (bank ^ 1u) * BANK_SIZE, zero, PAGE) != 0)
            return -4;
        k_msleep(PAGE_PAUSE_MS);
    }
    return 0;
}
