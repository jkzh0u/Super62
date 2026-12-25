/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RT950_FLASH_H
#define RT950_FLASH_H

#include "interfaces/nvmem.h"

/*
 * The W25Q32 on SPI2. Written and erased only between RT950_STORE and
 * RT950_STORE_END, which neither Radtel's firmware nor Ferrite uses: the
 * rest holds the radio's calibration, the bootloader's fonts and their
 * settings.
 */
#define RT950_STORE 0x0C8000u
#define RT950_STORE_END 0x0E0000u

extern const struct nvmOps rt950Flash_ops;

void rt950Flash_init(void);

/** The chip's maker and type, EF4016 for a W25Q32 */
uint32_t rt950Flash_id(void);

#endif /* RT950_FLASH_H */
