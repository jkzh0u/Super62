/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The saved channels (core/memch.h) in two banks of a flash, for the file
 * that sets up a radio's nonvolatile memory to include, once. It defines
 * first:
 *
 *   eflash          the flash, a struct nvmDevice
 *   MEMCH_BANK0     address of the first bank; the second follows it
 *   MEMCH_BANK_SIZE bytes of a bank, whole erase blocks
 *   MEMCH_MAGIC, MEMCH_VERSION
 *   BUILD_ASSERT()
 *
 * and calls memchLoad() at power on.
 */

#ifndef MEMCH_FLASH_H
#define MEMCH_FLASH_H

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
        ch->am = (r->rxTone & MEMCH_FM_AM) ? 1 : 0;
        ch->fm.txTone = r->txTone & 0x7f;
        ch->rxDcs = (r->flags & MEMCH_F_RX_DCS) ? 1 : 0;
        ch->txDcs = (r->flags & MEMCH_F_TX_DCS) ? 1 : 0;
        ch->rxDcsInv = (r->flags & MEMCH_F_RX_INV) ? 1 : 0;
        ch->txDcsInv = (r->flags & MEMCH_F_TX_INV) ? 1 : 0;
#ifdef CONFIG_AIRBAND_AM
        /* A slot does not say AM, all of the airband is */
        ch->am = r->rx >= 108000000 && r->rx < 137000000;
#endif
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
    r.flags = MEMCH_F_USED | ((ch->bandwidth == BW_25) ? MEMCH_F_WIDE : 0);
    if (ch->mode == OPMODE_FM) {
        r.flags |= (ch->fm.rxToneEn ? MEMCH_F_RX_TONE : 0)
                 | (ch->fm.txToneEn ? MEMCH_F_TX_TONE : 0)
                 | (ch->rxDcs ? MEMCH_F_RX_DCS : 0)
                 | (ch->txDcs ? MEMCH_F_TX_DCS : 0)
                 | (ch->rxDcsInv ? MEMCH_F_RX_INV : 0)
                 | (ch->txDcsInv ? MEMCH_F_TX_INV : 0);
        r.rxTone = (uint8_t)(ch->fm.rxTone | (ch->am ? MEMCH_FM_AM : 0));
        r.txTone = ch->fm.txTone;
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

#endif /* MEMCH_FLASH_H */
