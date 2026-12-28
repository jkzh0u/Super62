/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RT950_FLASH_H
#define RT950_FLASH_H

#include "interfaces/nvmem.h"

/*
 * The W25Q32 on SPI2. Written and erased in one place only: the store, which
 * neither Radtel's firmware (no address in V0.30 is in it) nor Ferrite uses.
 * The rest holds the radio's calibration, the bootloader's fonts, and Radtel's
 * own fonts, sounds and settings: it reads from 0x15C000 to past 0x1D4090, at
 * 0x1FF000 and all over from 0x200000, and an update does not put any of that
 * back. Nothing there may be written.
 */
#define RT950_STORE 0x0C8000u
#define RT950_STORE_END 0x0E0000u

/* The store, after what nvmem_rt950.c has in it from its start */
#define RT950_SATS 0x0D4000u /**< Satellites' orbits, 8 KB */
#define RT950_PLACES 0x0D6000u /**< Where channels are, 8 KB */
#define RT950_RECORD 0x0D8000u /**< TETRA's recording, 32 KB to the end */

extern const struct nvmOps rt950Flash_ops;

void rt950Flash_init(void);

/** The chip's maker and type, EF4016 for a W25Q32 */
uint32_t rt950Flash_id(void);

#endif /* RT950_FLASH_H */
