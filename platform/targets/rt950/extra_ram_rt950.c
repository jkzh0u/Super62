/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The AT32F403A starts with 96 KB of RAM and 256 KB of flash that runs at full
 * speed. One bit of its user system data (EOPB0, what others call an option
 * byte) makes that 224 KB and 128 KB. The bit is read at reset only.
 *
 * The user system data can only be erased as a whole, so what else is in it is
 * written back. Most of all the access protection (FAP): with it on, writing
 * the value that turns it off erases the whole flash, the bootloader too. It is
 * left as it was found, on or off, as Artery's own driver does.
 */

#include <stdbool.h>
#include <stdint.h>
#include "at32f403a.h"
#include "interfaces/delays.h"
#include "core/replay.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"

#define USD_BASE 0x1FFFF800u
#define USD_WORDS 24 /* 48 bytes: each has its complement beside it */
#define USD_FAP 0
#define USD_EOPB0 8 /* 0x1FFFF810 */
#define FAP_OFF 0xA5u
#define RAM_224K 0xFEu
#define RAM_96K 0xFFu

#define REG(a) (*(volatile uint32_t *)(0x40022000u + (a)))
#define FLASH_UNLOCK REG(0x04)
#define FLASH_USD_UNLOCK REG(0x08)
#define FLASH_STS REG(0x0C)
#define FLASH_CTRL REG(0x10)
#define FLASH_USD REG(0x1C)
#define SLIB_STS0 REG(0xCC)

#define STS_BUSY (1u << 0)
#define STS_ERRORS ((1u << 2) | (1u << 4))
#define STS_DONE (1u << 5)
#define CTRL_USD_PROGRAM (1u << 4)
#define CTRL_USD_ERASE (1u << 5)
#define CTRL_START (1u << 6)
#define CTRL_LOCK (1u << 7)
#define CTRL_USD_UNLOCKED (1u << 9)

static const volatile uint16_t *const usd =
    (const volatile uint16_t *)USD_BASE;

bool platform_extraRam(void)
{
    /* The byte and its complement: never taken for on by mistake */
    return usd[USD_EOPB0] == (uint16_t)(RAM_224K | (0xFFu ^ RAM_224K) << 8);
}

void *platform_replayMemory(uint8_t mode, size_t *size)
{
    /* rt950.ld */
    extern uint8_t _extra_tetra_end[], _mode_free[], _mode_end[], _extra_ambe[], _extra_player[];
    extern uint8_t _extra_dmrtx_end[];
    uint8_t *const extra = (uint8_t *)0x20018000;
    uint8_t *from, *to;

    if (!platform_extraRam())
        return NULL;
    switch (mode) {
        case OPMODE_TETRA:
            from = _extra_tetra_end; /* After direct mode's receiver */
            to = _extra_player;
            break;
        case OPMODE_FM:
            from = extra; /* No speech decoder in there */
            to = _extra_player;
            break;
        case OPMODE_DMR:
            from = _extra_dmrtx_end; /* Its receiver is in the other RAM */
            to = _extra_ambe;
            break;
        case OPMODE_NONE:
            return NULL;
        default:
            from = _mode_free;
            to = _mode_end;
            break;
    }
    *size = (size_t)(to - from);
    return from;
}

enum extraRamBlock platform_extraRamBlock(void)
{
    if (SLIB_STS0 & (1u << 3))
        return EXTRA_RAM_LOCKED; /* The manual rules the change out */
    if (platform_getVbat() < EXTRA_RAM_MIN_MV)
        return EXTRA_RAM_BATTERY;
    return EXTRA_RAM_FREE;
}

static bool finish(void)
{
    for (uint32_t i = 0; FLASH_STS & STS_BUSY; i++)
        if (i > 40000000u) /* Half a second and more: it takes 50 ms */
            return false;
    const bool ok = (FLASH_STS & STS_ERRORS) == 0;
    FLASH_STS = STS_ERRORS | STS_DONE;
    return ok;
}

static bool program(unsigned at, uint8_t value)
{
    FLASH_CTRL |= CTRL_USD_PROGRAM;
    ((volatile uint16_t *)USD_BASE)[at] = value; /* It adds the complement */
    const bool ok = finish();
    FLASH_CTRL &= ~CTRL_USD_PROGRAM;
    return ok;
}

bool platform_setExtraRam(bool on)
{
    if (platform_extraRamBlock() != EXTRA_RAM_FREE)
        return false;
    if (platform_extraRam() == on)
        return true;

    uint16_t old[USD_WORDS];
    for (unsigned i = 0; i < USD_WORDS; i++)
        old[i] = usd[i];
    const bool protected = (FLASH_USD & (1u << 1)) != 0;

    /* Nothing else from here to the reset: a few ms, 100 at most */
    __asm__ volatile("cpsid i" ::: "memory");
    WDT_CMD = WDT_RELOAD;
    if (FLASH_CTRL & CTRL_LOCK) {
        FLASH_UNLOCK = 0x45670123;
        FLASH_UNLOCK = 0xCDEF89AB;
    }
    FLASH_USD_UNLOCK = 0x45670123;
    FLASH_USD_UNLOCK = 0xCDEF89AB;
    if (!(FLASH_CTRL & CTRL_USD_UNLOCKED)) {
        FLASH_CTRL |= CTRL_LOCK;
        __asm__ volatile("cpsie i" ::: "memory");
        return false;
    }
    finish();
    FLASH_CTRL |= CTRL_USD_ERASE;
    FLASH_CTRL |= CTRL_START;
    finish();
    FLASH_CTRL &= ~CTRL_USD_ERASE;
    WDT_CMD = WDT_RELOAD;

    /* The protection first, then the new size, then the rest as it was */
    program(USD_FAP, protected ? 0x00 : FAP_OFF);
    if (on)
        program(USD_EOPB0, RAM_224K);
    for (unsigned i = 0; i < USD_WORDS; i++) {
        if (i != USD_FAP && i != USD_EOPB0 && old[i] != 0xFFFF)
            program(i, (uint8_t)old[i]);
    }
    FLASH_CTRL |= CTRL_LOCK;
    __asm__ volatile("dsb" ::: "memory");
    SCB_AIRCR = 0x05FA0004; /* It takes effect at a reset */
    for (;;)
        ;
}
