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
#include <zephyr/storage/flash_map.h>
#include "interfaces/nvmem.h"
#include "core/nvmem_access.h"
#include "core/nvmem_device.h"
#include "core/crc.h"
#include "drivers/NVM/eeep.h"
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

#include "drivers/NVM/memch_flash.h"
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
static uint16_t vfoCrc;
static bool ready;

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
    if (nvm_read(1, 0, EEEP_SETTINGS, settings, sizeof(settings_t)) < 0)
        return -1;

    settingsCrc = crc_ccitt(settings, sizeof(settings_t));
    return 0;
}

int nvm_writeSettings(const settings_t *settings)
{
    if (!ready)
        return -1;

    uint16_t crc = crc_ccitt(settings, sizeof(settings_t));
    if (crc == settingsCrc)
        return 0;
    if (nvm_write(1, 0, EEEP_SETTINGS, settings, sizeof(settings_t)) < 0)
        return -1;

    settingsCrc = crc;
    return 0;
}

int nvm_writeSettingsAndVfo(const settings_t *settings, const channel_t *vfo)
{
    if (!ready)
        return -1;

    uint16_t crc = crc_ccitt(vfo, sizeof(channel_t));
    if (crc != vfoCrc) {
        if (nvm_write(1, 0, EEEP_VFO, vfo, sizeof(channel_t)) < 0)
            return -1;
        vfoCrc = crc;
    }

    return nvm_writeSettings(settings);
}
