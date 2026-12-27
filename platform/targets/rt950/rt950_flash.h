/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RT950_FLASH_H
#define RT950_FLASH_H

#include "interfaces/nvmem.h"

/*
 * The W25Q32 on SPI2. Written and erased only in two places: the store,
 * which neither Radtel's firmware nor Ferrite uses, and the media area, for
 * sound and pictures, which Radtel's doesn't use (V0.30 refers to nothing
 * between the bootloader's fonts, up to 0x15CFFF, and its voice prompts, from
 * 0x200000) and where Ferrite has its pictures. The rest holds the radio's
 * calibration, the bootloader's fonts, their settings and updates.
 */
#define RT950_STORE 0x0C8000u
#define RT950_STORE_END 0x0E0000u
#define RT950_MEDIA 0x160000u
#define RT950_MEDIA_END 0x200000u

/* The store, after what nvmem_rt950.c has in it from its start */
#define RT950_SATS 0x0D4000u /**< Satellites' orbits, 8 KB */
#define RT950_PLACES 0x0D6000u /**< Where channels are, 8 KB */
#define RT950_STORE_FREE 0x0D8000u /**< 32 KB for what comes */

/* The media area */
#define RT950_CALLS RT950_MEDIA /**< Saved calls, 320 KB */
#define RT950_PICTURES 0x1B0000u /**< Saved pictures, 320 KB */

extern const struct nvmOps rt950Flash_ops;

void rt950Flash_init(void);

/** The chip's maker and type, EF4016 for a W25Q32 */
uint32_t rt950Flash_id(void);

#endif /* RT950_FLASH_H */
