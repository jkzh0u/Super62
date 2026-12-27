/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The block of satellite orbits (core/satpass.h) kept in flash for orbits
 * that come later, say over the console: two copies, the newer one good one
 * read, so losing power while it is written leaves the old one. The update
 * file's own block (scripts/rt950/mkbtf.py) is used instead if its orbits
 * are newer.
 */

#ifndef SATSTORE_H
#define SATSTORE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Keep a block; its sequence number is set here.
 *
 * @param block: header and records as mkbtf.py makes them, CRC included.
 * @param len: its size.
 * @return 0, -1 if it is not a valid block or the write failed.
 */
int sats_store(const void *block, size_t len);

/**
 * The block kept.
 *
 * @return its size, 0 if there is none or it does not fit in max.
 */
size_t sats_load(void *block, size_t max);

#ifdef __cplusplus
}
#endif

#endif /* SATSTORE_H */
