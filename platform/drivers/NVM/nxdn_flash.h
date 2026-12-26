/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The NXDN trunk table in SPI flash, for the target's nvmem file to include
 * once, as memch_flash.h: it defines NXDN_BANK0, NXDN_BANK_SIZE, NXDN_MAGIC
 * and `eflash` before.
 */

#ifndef NXDN_FLASH_H
#define NXDN_FLASH_H

#ifndef NXDN_SCRATCH /* Where a copy goes that is only read past */
#define NXDN_SCRATCH
#endif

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
        static uint8_t scratch[512] NXDN_SCRATCH;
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

#endif /* NXDN_FLASH_H */
