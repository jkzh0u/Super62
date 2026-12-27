/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CHLIST_STORE_C62_H
#define CHLIST_STORE_C62_H

#include <stddef.h>

/*
 * The channel list edited on the radio (core/chlist_edit.h), kept in
 * channel_edit_partition: two banks of 64 kB, written in turn. A bank is a
 * header page (magic, version, sequence number, image length, CRC of the
 * image, CRC of the flashed list it was made from), written last, then the
 * image from the next page on. At power on the valid bank with the highest
 * sequence number is used, so a save cut short leaves the one before. An
 * edited list made from a flashed list that has since been replaced
 * (cskburn, the web flasher) is ignored: the new flashed list wins.
 *
 * The banks were at 0x380000 before, in OEM data. While neither bank of the
 * partition has a valid header, those are read instead (never erased or
 * written); the next save goes to the partition. Restoring the flashed list
 * leaves a header with no image in the partition, so that the old edits do
 * not come back.
 */

/**
 * Find the edited list to use.
 *
 * @param image: destination, the image in the flash (memory mapped).
 * @param len: destination, its length.
 * @return 0 if there is one, -1 if none, -2 if there is one made from
 * another flashed list (not used).
 */
int chlistStore_find(const void **image, size_t *len);

/**
 * The edited list found could not be opened after all: it is not in use
 * (che_isEdited() says no).
 */
void chlistStore_rejected(void);

#endif /* CHLIST_STORE_C62_H */
