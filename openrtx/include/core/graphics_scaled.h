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
#include "core/graphics.h"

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

/**
 * What is behind everything the UI draws: a grey near black, as the panel's
 * black is not perfectly black either
 */
#define GFX_SCALED_BACK 8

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

/** The same for the bands with the panel's rows from top up to end only */
void gfxScaled_renderRows(const uint8_t *list, size_t len, int top, int end);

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

/**
 * Of graphics.c: add an item to the list being built.
 *
 * @param type: GFX_DL_..., stored first.
 * @param n: bytes after it.
 * @return where they go; NULL if the list is full.
 */
uint8_t *gfxScaled_item(uint8_t type, size_t n);

/**
 * The last frame rendered, as a list: for a copy of the screen elsewhere.
 * The UI's thread changes it, so only a thread that runs before that one may
 * read it, without sleeping meanwhile.
 *
 * @param len: set to its bytes.
 * @param seq: set to a count that changes with each frame.
 * @return the list; NULL while the next one is being drawn, or if the frame
 * did not fit.
 */
const uint8_t *gfxScaled_frame(size_t *len, uint32_t *seq);

/*
 * Drawing in the panel's own pixels, for screens made for it. They go in the
 * same list, in order with what the rest of the UI draws.
 */

/**
 * The UI's font at its own size, a pixel for a pixel: these are the glyphs a
 * screen drawn without scaling has, in larger sizes too.
 */
enum fullFont {
    FULL_5PT = 10, /* After the fonts of graphics.c */
    FULL_6PT,
    FULL_7PT,
    FULL_8PT,
    FULL_9PT,
    FULL_10PT,
    FULL_12PT,
    FULL_16PT,
    FULL_18PT,
    FULL_24PT,
    FULL_12PT_BOLD,
    FULL_16PT_BOLD,
    FULL_18PT_BOLD,
};

/** Draw what follows this much lower: below a screen's name */
void gfxFull_shift(int dy);

/** @return what was set with it */
int gfxFull_shifted(void);

/** A filled rectangle */
void gfxFull_rect(int x, int y, int w, int h, color_t colour);

/**
 * A line of text.
 *
 * @param x: its left edge, middle or right edge, as align says.
 * @param y: its baseline.
 */
void gfxFull_text(int x, int y, enum fullFont font, textAlign_t align,
                  color_t colour, const char *text);

/** @return the width of a text */
int gfxFull_width(enum fullFont font, const char *text);

/** @return the height of a font's capitals and digits */
int gfxFull_capHeight(enum fullFont font);

/**
 * Rows drawn by a function, for what would take many items. It is called
 * when the list is drawn, once for each band the rows are in, and draws with
 * gfxFull_fill() and gfxFull_pixels() only.
 */
void gfxFull_paint(int y, int h, void (*paint)(void));

/** From such a function: the first row of the band being drawn */
int gfxFull_bandTop(void);

/** From such a function: a filled rectangle */
void gfxFull_fill(int x, int y, int w, int h, color_t colour);

/** From such a function: a row of pixels of 5, 6 and 5 bits, on the screen */
void gfxFull_pixels(int x, int y, int w, const uint16_t *pixels);

#ifdef __cplusplus
}
#endif

#endif /* GRAPHICS_SCALED_H */
