/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GRAPHICS_SCALED_H
#define GRAPHICS_SCALED_H

#include <stddef.h>
#include <stdint.h>
#include "hwconfig.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * A screen with more pixels than the UI is laid out for, and no room in RAM
 * for a framebuffer (CONFIG_GFX_SCALED).
 *
 * The UI draws on CONFIG_SCREEN_WIDTH x CONFIG_SCREEN_HEIGHT as on any other
 * radio. graphics.c records the calls (its display list) in place of drawing
 * them, and this draws the list at one and a half times the size, with fonts
 * and symbols made for it, a band of rows at a time. A band that has not
 * changed since the last frame is not sent.
 */

/** Pixels of the panel */
#define GFX_SCALED_WIDTH (CONFIG_SCREEN_WIDTH * 3 / 2)
#define GFX_SCALED_HEIGHT ((CONFIG_SCREEN_HEIGHT * 3 + 1) / 2)

/** Rows of a band: a buffer of this many rows is all the RAM drawing takes */
#ifndef GFX_BAND_ROWS
#define GFX_BAND_ROWS 16
#endif

/**
 * Draw a display list on the panel.
 *
 * @param list: items, as graphics.c describes them.
 * @param len: bytes of the list.
 */
void gfxScaled_render(const uint8_t *list, size_t len);

/** Send every band at the next render, as after the panel was reset */
void gfxScaled_invalidate(void);

/**
 * Remove the items of a list that a later filled rectangle covers.
 *
 * @return the new length.
 */
size_t gfxScaled_compact(uint8_t *list, size_t len);

/**
 * Of the display driver: send a band to the panel.
 *
 * @param y: first row.
 * @param rows: how many.
 * @param pixels: GFX_SCALED_WIDTH x rows, RGB565.
 */
void display_sendBand(uint16_t y, uint16_t rows, const uint16_t *pixels);

#ifdef __cplusplus
}
#endif

#endif /* GRAPHICS_SCALED_H */
