/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FLASH_GUARD_C62_H
#define FLASH_GUARD_C62_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The only part of the C62's flash the firmware may erase or write: its own
 * settings, saved calls, channel edits and log (c62.dts). Below it are the
 * firmware, the DSP image and factory resources; from C62_FLASH_WRITE_END on
 * are the OEM screens and font (0x350000-0x3a0000) and the factory
 * calibration (0x3b0000).
 */
#define C62_FLASH_WRITE_START 0x2b0000u
#define C62_FLASH_WRITE_END 0x350000u

/** @return true if all len bytes from addr may be erased or written. */
static inline bool c62Flash_writable(uint32_t addr, size_t len)
{
    return addr >= C62_FLASH_WRITE_START && addr <= C62_FLASH_WRITE_END
        && len <= C62_FLASH_WRITE_END - addr;
}

#endif /* FLASH_GUARD_C62_H */
