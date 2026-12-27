/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PICTURES_H
#define PICTURES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/datetime.h"
#include "protocols/SSTV/Sstv.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * SSTV pictures saved as the user asks, in flash that the radio gives
 * (CONFIG_SAVED_PICTURES): a slot each. Of four pixels, the green of each is
 * kept, and how far red and blue are from it on average: 10 bits a pixel
 * instead of 16. A slot's header is written last, so power lost while saving
 * leaves no picture, never half of one.
 */
#define PICTURES_MAX 5
#define PICTURE_SLOT 0x10000u

struct pictureInfo {
    datetime_t when; /**< When it was saved, UTC; month 0: not known */
    uint8_t rows;
    bool broken;     /**< The signal was lost before its end */
    char mode[11];   /**< "Martin 1"... */
    uint8_t slot;    /**< For pictures_row() and pictures_delete() */
};

enum pictureSave {
    PICTURE_SAVED,
    PICTURE_FULL,   /**< Delete one first */
    PICTURE_FAILED, /**< No whole picture to save, or the flash's fault */
};

/** @return how many are saved */
uint8_t pictures_count(void);

/** A saved picture, 0 the newest. @return false if there is none */
bool pictures_info(uint8_t n, struct pictureInfo *out);

/**
 * Read a row of a saved picture, from the top, as it is drawn on the screen
 * (red, green and blue in 5, 6 and 5 bits).
 *
 * @param slot: of the picture, from pictures_info().
 * @param y: below its rows.
 * @param rgb: SSTV_WIDTH pixels.
 */
bool pictures_row(uint8_t slot, unsigned y, uint16_t rgb[SSTV_WIDTH]);

bool pictures_delete(uint8_t slot);

/** Save the picture received; takes about a second */
enum pictureSave pictures_save(const struct sstv *s, const datetime_t *when);

/* The radio's: from the start of that flash */
bool pictureStore_read(uint32_t at, void *data, size_t len);
bool pictureStore_write(uint32_t at, const void *data, size_t len);
/** A slot's PICTURE_SLOT bytes */
bool pictureStore_erase(unsigned slot);

#ifdef __cplusplus
}
#endif

#endif /* PICTURES_H */
