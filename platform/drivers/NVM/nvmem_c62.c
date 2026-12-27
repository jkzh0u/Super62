/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Retevis C62 nonvolatile memory: settings and VFO in an emulated EEPROM
 * (eeep) on the CSK6 SPI flash, as on the CS7000.
 *
 * The flash also holds the firmware (executed in place), the DSP image and
 * the OEM factory resources, calibration included. Only the first 16 KiB of
 * the devicetree's storage_partition (0x2B0000, erased in every factory
 * dump examined) is used: eeep erases its whole partition when it finds no
 * valid page, so the partition below must stay inside storage_partition.
 */

#include <stddef.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/flash.h>
#include <drivers/csk6_flash.h>
#include <zephyr/storage/flash_map.h>
#include "interfaces/nvmem.h"
#include "core/fm_width.h"
#include "core/nvmem_access.h"
#include "core/nvmem_device.h"
#include "core/crc.h"
#include "drivers/NVM/eeep.h"
#include "drivers/NVM/flash_guard_c62.h"
#include "drivers/NVM/flash_zephyr.h"
#include "hwconfig.h"
#if defined(CONFIG_MEMCH) || defined(CONFIG_TETRA_CALLREC)
#include "core/chlist.h"
#endif
#ifdef CONFIG_TETRA_CALLREC
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>
#include "protocols/TETRA/TetraCallStore.h"
#endif
#ifdef CONFIG_MEMCH
#include <stdio.h>
#include "core/memch.h"
#include "rtx/rtx.h"
#endif

#define C62_EEEP_OFFSET FIXED_PARTITION_OFFSET(storage_partition)
#define C62_EEEP_SIZE (16 * 1024)

BUILD_ASSERT(C62_EEEP_SIZE <= FIXED_PARTITION_SIZE(storage_partition),
             "eeep area larger than the storage partition");
BUILD_ASSERT(C62_EEEP_OFFSET + FIXED_PARTITION_SIZE(storage_partition)
                 <= C62_FLASH_WRITE_END,
             "storage partition reaches the factory data");

/* eeep record ids, as on the CS7000 */
#define EEEP_VFO 0x0001
#define EEEP_SETTINGS 0x0002

/*
 * The flash controller that holds storage_partition (the "flash" alias
 * names the memory node, which is not a device)
 */
static struct nvmInfo eflashInfo;
static const struct nvmDevice eflash = {
    .priv = FIXED_PARTITION_DEVICE(storage_partition),
    .ops = &zephyr_flash_ops,
    .info = &eflashInfo,
};
EEEP_DEVICE_DEFINE(eeep)

static const struct nvmPartition memPartitions[] = {
    {
        .offset = C62_EEEP_OFFSET, // eeep storage
        .size = C62_EEEP_SIZE,
    },
};

static const struct nvmDescriptor memAreas[] = {
    {
        .name = "SPI flash",
        .dev = &eflash,
        .baseAddr = 0x00000000,
        .size = 0x400000, // 4 MiB
        .nbPart = ARRAY_SIZE(memPartitions),
        .partitions = memPartitions,
    },
    {
        .name = "Virtual EEPROM",
        .dev = &eeep,
        .baseAddr = 0x00000000,
        .size = 0xFFFFFFFF, // No physical size
        .nbPart = 0,
        .partitions = NULL,
    },
};

const struct nvmTable nvmTab = {
    .areas = memAreas,
    .nbAreas = ARRAY_SIZE(memAreas),
};

#ifdef CONFIG_MEMCH
/*
 * Saved channels (core/memch.h), after the eeep area in
 * storage_partition: two banks of 8 KiB, written in turn. A bank is the
 * slot table then, written last, a header with a sequence number and the
 * table's CRC: at power on the valid bank with the highest sequence number
 * is used, so a write cut short leaves the previous table.
 */
#define MEMCH_BANK_SIZE (8 * 1024)
#define MEMCH_BANK0 (C62_EEEP_OFFSET + C62_EEEP_SIZE)
#define MEMCH_MAGIC 0x48434d4fu /* "OMCH" */
#define MEMCH_VERSION 1

BUILD_ASSERT(C62_EEEP_SIZE + 2 * MEMCH_BANK_SIZE
                 <= FIXED_PARTITION_SIZE(storage_partition),
             "saved channels outside the storage partition");

/* One slot, 32 bytes */
struct memchRecord {
    char name[MEMCH_NAME_LEN + 1];
    uint32_t rx;
    uint32_t tx;
    uint8_t flags; /* MEMCH_F_... */
    uint8_t rxTone;
    uint8_t txTone;
    uint8_t power; /* Hundreds of mW */
    /*
     * Was reserved (zero), so a slot from before is an FM one:
     * mode: enum opmode, 0 for FM, | MEMCH_M_RX_ONLY.
     * DMR, NXDN, M17: rxTone and txTone the codes of struct memchCodes
     * (rx, tx), tg its talkgroup (24 bits, little endian). FM: unused.
     */
    uint8_t mode;
    uint8_t tg[3];
} __attribute__((packed));

#define MEMCH_M_MODE 0x7f
#define MEMCH_M_RX_ONLY 0x80

#define MEMCH_F_USED 0x01
#define MEMCH_F_WIDE 0x02
#define MEMCH_F_RX_TONE 0x04
#define MEMCH_F_TX_TONE 0x08
#define MEMCH_F_RX_DCS 0x10
#define MEMCH_F_TX_DCS 0x20
#define MEMCH_F_RX_INV 0x40
#define MEMCH_F_TX_INV 0x80

struct memchHeader {
    uint32_t magic;
    uint16_t version;
    uint16_t slots;
    uint32_t seq;
    uint32_t crc;
} __attribute__((packed));

BUILD_ASSERT(sizeof(struct memchHeader)
                     + MEMCH_SLOTS * sizeof(struct memchRecord)
                 <= MEMCH_BANK_SIZE,
             "saved channel table larger than a bank");

static struct memchRecord memTable[MEMCH_SLOTS];
static uint32_t memSeq;
static uint8_t memBank; /* Bank holding the current table */
static bool memReady;

static void memchLoad(void)
{
    int best = -1;
    struct memchHeader h, bestH = { 0 };

    memset(memTable, 0, sizeof(memTable));
    memReady = true;
    for (int b = 0; b < 2; b++) {
        uint32_t base = MEMCH_BANK0 + (uint32_t)b * MEMCH_BANK_SIZE;
        if (nvm_devRead(&eflash, base, &h, sizeof(h)) < 0)
            continue;
        if (h.magic != MEMCH_MAGIC || h.version != MEMCH_VERSION
            || h.slots != MEMCH_SLOTS)
            continue;
        if (best >= 0 && (int32_t)(h.seq - bestH.seq) <= 0)
            continue;
        if (nvm_devRead(&eflash, base + sizeof(h), memTable, sizeof(memTable))
            < 0)
            continue;
        if (chlist_crc32(memTable, sizeof(memTable)) != h.crc)
            continue;
        best = b;
        bestH = h;
    }

    if (best < 0) {
        memset(memTable, 0, sizeof(memTable));
        memSeq = 0;
        memBank = 1; /* The first write goes to bank 0 */
        return;
    }

    /* Read the chosen bank again: the loop may have left the other one */
    nvm_devRead(&eflash,
                MEMCH_BANK0 + (uint32_t)best * MEMCH_BANK_SIZE
                    + sizeof(struct memchHeader),
                memTable, sizeof(memTable));
    memSeq = bestH.seq;
    memBank = (uint8_t)best;
}

/** Write the table to the other bank, then make it the current one */
static int memchStore(void)
{
    uint8_t bank = memBank ^ 1;
    uint32_t base = MEMCH_BANK0 + (uint32_t)bank * MEMCH_BANK_SIZE;
    struct memchHeader h = {
        .magic = MEMCH_MAGIC,
        .version = MEMCH_VERSION,
        .slots = MEMCH_SLOTS,
        .seq = memSeq + 1,
        .crc = chlist_crc32(memTable, sizeof(memTable)),
    };

    if (nvm_devErase(&eflash, base, MEMCH_BANK_SIZE) < 0)
        return -1;
    if (nvm_devWrite(&eflash, base + sizeof(h), memTable, sizeof(memTable)) < 0)
        return -1;
    if (nvm_devWrite(&eflash, base, &h, sizeof(h)) < 0)
        return -1;

    memSeq = h.seq;
    memBank = bank;
    return 0;
}

bool memch_ready(void)
{
    return memReady;
}

bool memch_used(uint16_t slot)
{
    return slot < MEMCH_SLOTS && (memTable[slot].flags & MEMCH_F_USED);
}

/** A mode a slot can hold */
static bool memchMode(uint8_t mode)
{
    switch (mode) {
        case OPMODE_FM:
#ifdef CONFIG_DMR_RX
        case OPMODE_DMR:
#endif
#ifdef CONFIG_M17
        case OPMODE_M17:
#endif
#ifdef CONFIG_TETRA
        case OPMODE_TETRA:
#endif
#ifdef CONFIG_NXDN_RX
        case OPMODE_NXDN:
#endif
#ifdef CONFIG_P25_RX
        case OPMODE_P25:
#endif
#ifdef CONFIG_DSTAR
        case OPMODE_DSTAR:
#endif
#ifdef CONFIG_YSF
        case OPMODE_YSF:
#endif
#ifdef CONFIG_DPMR
        case OPMODE_DPMR:
#endif
            return true;
        default:
            return false;
    }
}

/** The modes whose slots keep codes (struct memchCodes) */
static bool memchHasCodes(uint8_t mode)
{
    return mode == OPMODE_DMR || mode == OPMODE_NXDN || mode == OPMODE_M17
        || mode == OPMODE_DPMR;
}

static uint8_t memchSlotMode(const struct memchRecord *r)
{
    uint8_t mode = r->mode & MEMCH_M_MODE;
    return (mode == 0) ? OPMODE_FM : mode;
}

bool memch_read(uint16_t slot, channel_t *ch)
{
    if (!memch_used(slot))
        return false;

    const struct memchRecord *r = &memTable[slot];
    memset(ch, 0, sizeof(*ch));
    ch->mode = memchSlotMode(r);
    ch->rx_only = (r->mode & MEMCH_M_RX_ONLY) ? 1 : 0;
    if (ch->mode == OPMODE_NXDN)
        ch->rx_only = memch_nxdnRxOnly(r->rxTone, r->txTone, ch->rx_only);
    if (ch->mode == OPMODE_DPMR)
        ch->rx_only = memch_dpmrRxOnly(r->txTone);
    ch->bandwidth = (r->flags & MEMCH_F_WIDE) ? BW_25 : BW_12_5;
    ch->rx_frequency = r->rx;
    ch->tx_frequency = r->tx;
    ch->power = (uint32_t)r->power * 100;
    if (ch->mode == OPMODE_FM) {
        ch->fm.rxToneEn = (r->flags & MEMCH_F_RX_TONE) ? 1 : 0;
        ch->fm.txToneEn = (r->flags & MEMCH_F_TX_TONE) ? 1 : 0;
        ch->fm.rxTone = r->rxTone & 0x7f;
        fmWidth_setAm(ch, (r->rxTone & MEMCH_FM_AM) != 0,
                      (r->txTone & MEMCH_FM_AM_NARROW) != 0);
        ch->fm.txTone = r->txTone & 0x7f;
        ch->rxDcs = (r->flags & MEMCH_F_RX_DCS) ? 1 : 0;
        ch->txDcs = (r->flags & MEMCH_F_TX_DCS) ? 1 : 0;
        ch->rxDcsInv = (r->flags & MEMCH_F_RX_INV) ? 1 : 0;
        ch->txDcsInv = (r->flags & MEMCH_F_TX_INV) ? 1 : 0;
    }
    strncpy(ch->name, r->name, sizeof(ch->name) - 1);
    return true;
}

bool memch_codes(uint16_t slot, struct memchCodes *codes)
{
    memset(codes, 0, sizeof(*codes));
    if (!memch_used(slot))
        return false;

    const struct memchRecord *r = &memTable[slot];
    if (memchHasCodes(memchSlotMode(r))) {
        codes->rx = r->rxTone;
        codes->tx = r->txTone;
        if (memchSlotMode(r) == OPMODE_NXDN)
            codes->tx &= (uint8_t)~MEMCH_NXDN96_TX;
        if (memchSlotMode(r) == OPMODE_DPMR)
            codes->tx &= (uint8_t)~MEMCH_DPMR_TX;
        codes->txTg = (uint32_t)r->tg[0] | ((uint32_t)r->tg[1] << 8)
                    | ((uint32_t)r->tg[2] << 16);
    }
    return true;
}

int memch_write(uint16_t slot, const channel_t *ch,
                const struct memchCodes *codes)
{
    if (slot >= MEMCH_SLOTS || !memchMode(ch->mode))
        return -1;

    struct memchRecord r;
    memset(&r, 0, sizeof(r));
    r.rx = ch->rx_frequency;
    r.tx = ch->tx_frequency;
    r.mode = (uint8_t)(((ch->mode == OPMODE_FM) ? 0 : ch->mode)
                       | (ch->rx_only ? MEMCH_M_RX_ONLY : 0));
    r.flags = MEMCH_F_USED | ((ch->bandwidth & 1) ? MEMCH_F_WIDE : 0);
    if (ch->mode == OPMODE_FM) {
        r.flags |= (ch->fm.rxToneEn ? MEMCH_F_RX_TONE : 0)
                 | (ch->fm.txToneEn ? MEMCH_F_TX_TONE : 0)
                 | (ch->rxDcs ? MEMCH_F_RX_DCS : 0)
                 | (ch->txDcs ? MEMCH_F_TX_DCS : 0)
                 | (ch->rxDcsInv ? MEMCH_F_RX_INV : 0)
                 | (ch->txDcsInv ? MEMCH_F_TX_INV : 0);
        r.rxTone = (uint8_t)(ch->fm.rxTone | (ch->am ? MEMCH_FM_AM : 0));
        r.txTone = (uint8_t)(ch->fm.txTone
                             | (fmWidth_amNarrow(ch) ? MEMCH_FM_AM_NARROW : 0));
    } else if (memchHasCodes(ch->mode)) {
        struct memchCodes kept;
        if (codes == NULL) {
            memch_codes(slot, &kept);
            if (!memch_used(slot) || memchSlotMode(&memTable[slot]) != ch->mode)
                memset(&kept, 0, sizeof(kept));
            codes = &kept;
        }
        r.rxTone = codes->rx;
        r.txTone = codes->tx;
        if (ch->mode == OPMODE_NXDN
            && memch_storeNxdn96(r.rxTone, &r.txTone, ch->rx_only))
            r.mode |= MEMCH_M_RX_ONLY;
        if (ch->mode == OPMODE_DPMR) {
            r.txTone = memch_storeDpmr(r.txTone, ch->rx_only);
            r.mode |= MEMCH_M_RX_ONLY;
        }
        r.tg[0] = (uint8_t)codes->txTg;
        r.tg[1] = (uint8_t)(codes->txTg >> 8);
        r.tg[2] = (uint8_t)(codes->txTg >> 16);
    }
    uint32_t p = (ch->power + 50) / 100;
    r.power = (uint8_t)((p > 255) ? 255 : p);
    if (ch->name[0] != '\0')
        strncpy(r.name, ch->name, MEMCH_NAME_LEN);
    else
        snprintf(r.name, sizeof(r.name), "%lu.%05lu",
                 (unsigned long)(ch->rx_frequency / 1000000),
                 (unsigned long)(ch->rx_frequency % 1000000 / 10));

    struct memchRecord old = memTable[slot];
    memTable[slot] = r;
    if (memchStore() < 0) {
        memTable[slot] = old;
        return -1;
    }
    return 0;
}

int memch_save(uint16_t slot, const channel_t *ch)
{
    return memch_write(slot, ch, NULL);
}

int memch_rename(uint16_t slot, const char *name)
{
    if (!memch_used(slot))
        return -1;

    struct memchRecord old = memTable[slot];
    memset(memTable[slot].name, 0, sizeof(memTable[slot].name));
    strncpy(memTable[slot].name, name, MEMCH_NAME_LEN);
    if (memchStore() < 0) {
        memTable[slot] = old;
        return -1;
    }
    return 0;
}

int memch_delete(uint16_t slot)
{
    if (!memch_used(slot))
        return 0;

    struct memchRecord old = memTable[slot];
    memset(&memTable[slot], 0, sizeof(memTable[slot]));
    if (memchStore() < 0) {
        memTable[slot] = old;
        return -1;
    }
    return 0;
}

uint16_t memch_count(void)
{
    uint16_t n = 0;
    for (uint16_t i = 0; i < MEMCH_SLOTS; i++)
        n += memch_used(i) ? 1 : 0;
    return n;
}

int memch_nth(uint16_t n)
{
    for (uint16_t i = 0; i < MEMCH_SLOTS; i++) {
        if (memch_used(i) && n-- == 0)
            return i;
    }
    return -1;
}
#endif /* CONFIG_MEMCH */

#ifdef CONFIG_NXDN_RX
/*
 * The NXDN trunk table (the channel numbers learnt, OpMode_NXDN.cpp), after
 * the saved channels in storage_partition: two banks of 4 KiB written in
 * turn, as theirs; at power on the valid one with the highest sequence
 * number is read.
 */
#define NXDN_BANK_SIZE (4 * 1024)
#define NXDN_BANK0 (C62_EEEP_OFFSET + C62_EEEP_SIZE + 2 * (8 * 1024))
#define NXDN_MAGIC 0x4e44584eu /* "NXDN" */

BUILD_ASSERT(C62_EEEP_SIZE + 2 * (8 * 1024) + 2 * NXDN_BANK_SIZE
                 <= FIXED_PARTITION_SIZE(storage_partition),
             "NXDN table outside the storage partition");

struct nxdnHeader {
    uint32_t magic;
    uint32_t seq;
    uint32_t len;
    uint32_t crc;
};

static uint32_t nxdnSeq;
static int8_t nxdnBank = -1; /* Bank holding the newest table, -1: none */
static bool nxdnScanned;

bool nvm_readNxdnTable(void *buf, size_t len)
{
    struct nxdnHeader h, best = { 0 };
    nxdnScanned = true;
    nxdnBank = -1;
    if (len > NXDN_BANK_SIZE - sizeof(h))
        return false;
    for (int b = 0; b < 2; b++) {
        uint32_t base = NXDN_BANK0 + (uint32_t)b * NXDN_BANK_SIZE;
        if (nvm_devRead(&eflash, base, &h, sizeof(h)) < 0)
            continue;
        if (h.magic != NXDN_MAGIC || h.len != len)
            continue;
        if (nxdnBank >= 0 && (int32_t)(h.seq - best.seq) <= 0)
            continue;
        if (nvm_devRead(&eflash, base + sizeof(h), buf, len) < 0
            || chlist_crc32(buf, len) != h.crc)
            continue;
        nxdnBank = (int8_t)b;
        best = h;
    }
    if (nxdnBank < 0)
        return false;
    nvm_devRead(&eflash,
                NXDN_BANK0 + (uint32_t)nxdnBank * NXDN_BANK_SIZE + sizeof(h),
                buf, len);
    nxdnSeq = best.seq;
    return true;
}

int nvm_writeNxdnTable(const void *buf, size_t len)
{
    struct nxdnHeader h;
    if (len > NXDN_BANK_SIZE - sizeof(h))
        return -1;
    if (!nxdnScanned) {
        /* Which bank is current: read into nowhere useful first */
        static uint8_t scratch[512];
        if (len <= sizeof(scratch))
            nvm_readNxdnTable(scratch, len);
    }
    uint8_t bank = (nxdnBank == 0) ? 1 : 0;
    uint32_t base = NXDN_BANK0 + (uint32_t)bank * NXDN_BANK_SIZE;
    h.magic = NXDN_MAGIC;
    h.seq = nxdnSeq + 1;
    h.len = (uint32_t)len;
    h.crc = chlist_crc32(buf, len);
    if (nvm_devErase(&eflash, base, NXDN_BANK_SIZE) < 0)
        return -1;
    if (nvm_devWrite(&eflash, base + sizeof(h), buf, len) < 0)
        return -1;
    if (nvm_devWrite(&eflash, base, &h, sizeof(h)) < 0)
        return -1;
    nxdnSeq = h.seq;
    nxdnBank = (int8_t)bank;
    return 0;
}
#endif /* CONFIG_NXDN_RX */

#ifdef CONFIG_TETRA_CALLREC
/*
 * TETRA calls saved on the radio (TetraCallStore.h), in
 * call_store_partition: each call from the start of a 4 kB sector, a
 * header then its speech frames, as many sectors as it takes. The header is
 * written last, so that a call cut short by a power loss is not seen. A
 * new call goes after the newest one, back at the start when it would not
 * fit before the end, and the calls it writes over are dropped. Deleting
 * clears a word of the header.
 */
#define CALL_BASE FIXED_PARTITION_OFFSET(call_store_partition)
#define CALL_SIZE FIXED_PARTITION_SIZE(call_store_partition)
#define CALL_SECTOR 4096u
#define CALL_SECTORS (CALL_SIZE / CALL_SECTOR)
#define CALL_MAGIC 0x4c414354u /* "TCAL": before 0.6.1, no frequency */
#define CALL_MAGIC2 0x32414354u /* "TCA2": with frequency and channel */
#define CALL_HDR 64u
#define CALL_HDR2 128u
/* Written a page at a time, with a pause after each erase and page */
#define CALL_PAGE 256u

/* A call's info as saved before 0.6.1: the start of callStoreInfo */
struct callInfo1 {
    uint32_t seq;
    uint32_t dst;
    uint32_t talkers[CALLSTORE_TALKERS];
    uint32_t frames;
    uint16_t la;
    uint16_t year;
    uint16_t dayOfYear;
    uint32_t secOfDay;
    uint8_t flags;
};

struct callHeader1 {
    uint32_t magic;
    uint32_t live; /* 0xffffffff, 0 once deleted */
    struct callInfo1 info;
    uint32_t crc;  /* Of info */
} __attribute__((packed));

struct callHeader {
    uint32_t magic;
    uint32_t live; /* 0xffffffff, 0 once deleted */
    struct callStoreInfo info;
    uint32_t crc;  /* Of info */
} __attribute__((packed));

BUILD_ASSERT(sizeof(struct callHeader1) <= CALL_HDR, "call header too long");
BUILD_ASSERT(sizeof(struct callHeader) <= CALL_HDR2, "call header too long");
BUILD_ASSERT(offsetof(struct callStoreInfo, hz) >= sizeof(struct callInfo1),
             "old call info is not a prefix");
BUILD_ASSERT(CALL_SECTORS <= 255, "call store too large for the index");
BUILD_ASSERT(CALL_BASE + CALL_SIZE <= C62_FLASH_WRITE_END,
             "call store reaches the factory data");

/* The calls saved, newest first */
static struct {
    uint32_t seq;
    uint8_t sector;
    uint8_t sectors;
    bool v2; /* Header of CALL_HDR2 */
} calls[CALL_SECTORS];
static uint16_t nCalls;
static uint32_t nextSeq = 1;
static bool callsReady;
static K_MUTEX_DEFINE(callMutex);

static uint8_t sectorsOf(uint32_t frames, bool v2)
{
    uint32_t bytes = (v2 ? CALL_HDR2 : CALL_HDR)
                   + frames * CALLSTORE_FRAME_BYTES;
    return (uint8_t)((bytes + CALL_SECTOR - 1) / CALL_SECTOR);
}

static uint32_t sectorAddr(uint8_t sector)
{
    return CALL_BASE + (uint32_t)sector * CALL_SECTOR;
}

/** Insert a call in the index, newest first */
static void indexAdd(uint32_t seq, uint8_t sector, uint8_t sectors, bool v2)
{
    uint16_t i = nCalls;
    while (i > 0 && calls[i - 1].seq < seq) {
        calls[i] = calls[i - 1];
        i--;
    }
    calls[i].seq = seq;
    calls[i].sector = sector;
    calls[i].sectors = sectors;
    calls[i].v2 = v2;
    nCalls++;
}

static void indexRemove(uint16_t i)
{
    for (; i + 1 < nCalls; i++)
        calls[i] = calls[i + 1];
    nCalls--;
}

static int indexFind(uint32_t seq)
{
    for (uint16_t i = 0; i < nCalls; i++) {
        if (calls[i].seq == seq)
            return i;
    }
    return -1;
}

/**
 * A call's header, either layout; an old one is read into the new with no
 * frequency or channel. v2: the frames start at CALL_HDR2.
 */
static bool readHeader(uint8_t sector, struct callHeader *h, bool *v2)
{
    if (nvm_devRead(&eflash, sectorAddr(sector), h, sizeof(*h)) < 0)
        return false;
    if (h->magic == CALL_MAGIC2) {
        *v2 = true;
        if (h->crc != chlist_crc32(&h->info, sizeof(h->info)))
            return false;
        h->info.channel[sizeof(h->info.channel) - 1] = '\0';
    } else if (h->magic == CALL_MAGIC) {
        struct callHeader1 h1;
        memcpy(&h1, h, sizeof(h1));
        *v2 = false;
        if (h1.crc != chlist_crc32(&h1.info, sizeof(h1.info)))
            return false;
        memset(&h->info, 0, sizeof(h->info));
        memcpy(&h->info, &h1.info, sizeof(h1.info));
        h->live = h1.live;
    } else {
        return false;
    }
    return h->info.frames > 0
        && sector + sectorsOf(h->info.frames, *v2) <= CALL_SECTORS;
}

/** Find the calls saved: at start-up */
static void callsLoad(void)
{
    struct callHeader h;
    bool v2;

    nCalls = 0;
    for (uint8_t s = 0; s < CALL_SECTORS;) {
        if (!readHeader(s, &h, &v2)) {
            s++;
            continue;
        }
        uint8_t n = sectorsOf(h.info.frames, v2);
        if (h.live == 0xffffffffu)
            indexAdd(h.info.seq, s, n, v2);
        if (h.info.seq >= nextSeq)
            nextSeq = h.info.seq + 1;
        s += n;
    }
    callsReady = true;
}

bool callStore_ready(void)
{
    return callsReady;
}

uint16_t callStore_count(void)
{
    return nCalls;
}

uint32_t callStore_maxFrames(void)
{
    return ((CALL_SECTORS - 1) * CALL_SECTOR - CALL_HDR2)
         / CALLSTORE_FRAME_BYTES;
}

bool callStore_info(uint16_t n, struct callStoreInfo *out)
{
    struct callHeader h;
    bool v2;
    bool ok = false;

    k_mutex_lock(&callMutex, K_FOREVER);
    if (n < nCalls && readHeader(calls[n].sector, &h, &v2)) {
        *out = h.info;
        ok = true;
    }
    k_mutex_unlock(&callMutex);
    return ok;
}

int callStore_read(uint32_t seq, uint32_t first, uint8_t *buf, uint32_t count)
{
    int ret = -1;

    k_mutex_lock(&callMutex, K_FOREVER);
    int i = indexFind(seq);
    if (i >= 0) {
        struct callHeader h;
        bool v2;
        if (readHeader(calls[i].sector, &h, &v2)) {
            if (first >= h.info.frames)
                count = 0;
            else if (first + count > h.info.frames)
                count = h.info.frames - first;
            uint32_t addr = sectorAddr(calls[i].sector)
                          + (v2 ? CALL_HDR2 : CALL_HDR)
                          + first * CALLSTORE_FRAME_BYTES;
            if (count == 0
                || nvm_devRead(&eflash, addr, buf,
                               count * CALLSTORE_FRAME_BYTES)
                       >= 0)
                ret = (int)count;
        }
    }
    k_mutex_unlock(&callMutex);
    return ret;
}

int callStore_save(struct callStoreInfo *info, const uint8_t *frames)
{
    if (!callsReady || info->frames == 0
        || info->frames > callStore_maxFrames())
        return -1;

    uint8_t n = sectorsOf(info->frames, true);

    /* After the newest call, or back at the start */
    k_mutex_lock(&callMutex, K_FOREVER);
    uint8_t start = 0;
    if (nCalls > 0)
        start = calls[0].sector + calls[0].sectors;
    if (start + n > CALL_SECTORS)
        start = 0;
    /* The calls in the way are dropped before anything is erased */
    for (uint16_t i = 0; i < nCalls;) {
        bool overlap = calls[i].sector < start + n
                    && calls[i].sector + calls[i].sectors > start;
        if (overlap)
            indexRemove(i);
        else
            i++;
    }
    info->seq = nextSeq++;
    k_mutex_unlock(&callMutex);

    for (uint8_t s = 0; s < n; s++) {
        k_mutex_lock(&callMutex, K_FOREVER);
        int ret = nvm_devErase(&eflash, sectorAddr(start + s), CALL_SECTOR);
        k_mutex_unlock(&callMutex);
        if (ret < 0)
            return -1;
        k_msleep(20);
    }

    uint32_t bytes = info->frames * CALLSTORE_FRAME_BYTES;
    uint32_t base = sectorAddr(start) + CALL_HDR2;
    for (uint32_t off = 0; off < bytes; off += CALL_PAGE) {
        uint32_t len = MIN(CALL_PAGE, bytes - off);
        k_mutex_lock(&callMutex, K_FOREVER);
        int ret = nvm_devWrite(&eflash, base + off, frames + off, len);
        k_mutex_unlock(&callMutex);
        if (ret < 0)
            return -1;
        k_msleep(2);
    }

    /* The header last: the call is there once it is written */
    struct callHeader h = {
        .magic = CALL_MAGIC2,
        .live = 0xffffffffu,
        .info = *info,
    };
    h.crc = chlist_crc32(&h.info, sizeof(h.info));
    k_mutex_lock(&callMutex, K_FOREVER);
    int ret = nvm_devWrite(&eflash, sectorAddr(start), &h, sizeof(h));
    if (ret >= 0)
        indexAdd(info->seq, start, n, true);
    k_mutex_unlock(&callMutex);
    return (ret < 0) ? -1 : 0;
}

int callStore_delete(uint32_t seq)
{
    int ret = -1;

    k_mutex_lock(&callMutex, K_FOREVER);
    int i = indexFind(seq);
    if (i >= 0) {
        uint32_t dead = 0;
        ret = nvm_devWrite(&eflash, sectorAddr(calls[i].sector) + 4, &dead,
                           sizeof(dead));
        if (ret >= 0) {
            indexRemove((uint16_t)i);
            ret = 0;
        }
    }
    k_mutex_unlock(&callMutex);
    return ret;
}
#endif /* CONFIG_TETRA_CALLREC */

/* CRCs of what is stored, to skip writes of unchanged data */
static uint16_t settingsCrc;
/* eeep.c refuses 255 bytes and more: they would never be saved */
_Static_assert(sizeof(settings_t) < 255, "settings_t too long to be saved");
static uint16_t vfoCrc;
static bool ready;

#ifdef CONFIG_TETRA_LOG
#include "protocols/TETRA/TetraLog.h"
#define NVM_LOG(...) tetraLog_printf(k_uptime_get(), __VA_ARGS__)
#else
#define NVM_LOG(...) \
    do {             \
    } while (0)
#endif

/**
 * Write a record and read it back: a flash chip that is write protected
 * ignores a write without an error (GitHub issue 19). Only then its ID and
 * lock are asked for, for the log.
 */
static int writeChecked(uint16_t id, const void *data, size_t len)
{
    static uint8_t back[256];
    int ret = nvm_write(1, 0, id, data, len);
    if (ret >= 0) {
        ret = nvm_read(1, 0, id, back, len);
        if (ret >= 0 && memcmp(back, data, len) == 0)
            return 0;
    }

    uint8_t jedec[4] = { 0 };
    flash_read_jedec_id(FIXED_PARTITION_DEVICE(storage_partition), jedec);
    NVM_LOG("settings NOT saved: record %u, error %d, flash %02x%02x%02x, "
            "locked %d",
            id, ret, jedec[0], jedec[1], jedec[2],
            flash_get_lock_status(FIXED_PARTITION_DEVICE(storage_partition)));
    return -1;
}

void nvm_init()
{
    if (zephirFlash_init(&eflash) < 0)
        return;
    /*
     * eeep writes records of any length at any address, and rewrites a
     * record header to mark it valid. The devicetree gives a 4-byte write
     * block, but the CSK6 driver programs any byte range and the NOR flash
     * clears bits of programmed bytes: allow single bytes, as on the CS7000.
     */
    eflashInfo.write_size = 1;
    ready = eeep_init(&eeep, 0, 0) == 0;
#ifdef CONFIG_MEMCH
    memchLoad();
#endif
#ifdef CONFIG_TETRA_CALLREC
    callsLoad();
#endif
}

void nvm_terminate()
{
    eeep_terminate(&eeep);
}

void nvm_readCalibData(void *buf)
{
    (void)buf;
}

void nvm_readHwInfo(hwInfo_t *info)
{
    (void)info;
}

int nvm_readVfoChannelData(channel_t *channel)
{
    if (!ready)
        return -1;

    memset(channel, 0x00, sizeof(channel_t));
    if (nvm_read(1, 0, EEEP_VFO, channel, sizeof(channel_t)) < 0)
        return -1;

    vfoCrc = crc_ccitt(channel, sizeof(channel_t));
    return 0;
}

int nvm_readSettings(settings_t *settings)
{
    if (!ready)
        return -1;

    memset(settings, 0x00, sizeof(settings_t));
    if (nvm_read(1, 0, EEEP_SETTINGS, settings, sizeof(settings_t)) < 0) {
        NVM_LOG("settings: none stored, defaults");
        return -1;
    }

    settingsCrc = crc_ccitt(settings, sizeof(settings_t));
    NVM_LOG("settings: loaded");
    return 0;
}

int nvm_writeSettings(const settings_t *settings)
{
    if (!ready)
        return -1;

    uint16_t crc = crc_ccitt(settings, sizeof(settings_t));
    if (crc == settingsCrc)
        return 0;
    if (writeChecked(EEEP_SETTINGS, settings, sizeof(settings_t)) < 0)
        return -1;

    settingsCrc = crc;
    NVM_LOG("settings saved");
    return 0;
}

int nvm_writeSettingsAndVfo(const settings_t *settings, const channel_t *vfo)
{
    if (!ready)
        return -1;

    uint16_t crc = crc_ccitt(vfo, sizeof(channel_t));
    if (crc != vfoCrc) {
        if (writeChecked(EEEP_VFO, vfo, sizeof(channel_t)) < 0)
            return -1;
        vfoCrc = crc;
    }

    return nvm_writeSettings(settings);
}
