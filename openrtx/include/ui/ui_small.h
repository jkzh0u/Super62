/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef UI_SMALL_H
#define UI_SMALL_H

#include <stdbool.h>
#include <stdint.h>
#include "core/graphics.h"
#include "ui/ui_default.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The parts the screens of a 160 x 128 radio with a status bar and a footer
 * (the C62) are made of: Super950's look (ui_tall.h) on a smaller screen.
 */
#if defined(CONFIG_UI_STATUS_BAR) && !defined(CONFIG_UI_TALL)
#define UI_SMALL

/* All greys are multiples of 8, as RGB565 keeps those neutral */
extern const color_t smallBack;  /**< Behind everything: gfx_clearScreen() */
extern const color_t smallBlock; /**< A block */
extern const color_t smallMuted; /**< Labels */
extern const color_t smallOff;   /**< Nothing there, the picked block's edge */
extern const color_t smallRule;  /**< Thin lines */

/** A filled box, its corners cut: 0 square to 3 */
void small_box(int x, int y, int w, int h, uint8_t radius, color_t colour);

/** A block across the screen; the one picked has an outline */
void small_block(int y, int h, bool picked);

/** A, B...: filled for the one picked, else an outline. 11 x 11. */
void small_badge(int x, int y, const char *letter, color_t colour, bool picked);

/** A section's title, and a line from it to the right */
void small_section(int baseline, const char *title);

/** A label and its value, one of three in a row */
struct smallDetail {
    const char *label;
    const char *value;
    color_t colour;
};
void small_details(int y, const struct smallDetail d[3]);

/** The same on one thin line, SMALL_LINE_H high: what is empty is left out */
#define SMALL_LINE_H 13
void small_line(int y, const struct smallDetail d[3]);

/** One line of a list of what was heard: who, from whom, how long ago */
struct smallHeard {
    const char *left;
    color_t leftColour;
    const char *middle;
    color_t middleColour;
    const char *right;
};

/** A main screen with no call on it */
struct smallMain {
    const char *badge; /**< Amber, before the place; NULL for none */
    const char *place; /**< VFO, Ch 7, Home 2/5 */
    color_t placeColour;
    const char *doing; /**< Listening, Receiving */
    color_t doingColour;
    const char *name; /**< Large; NULL: the frequency is */
    uint32_t hz;
    color_t colour;
    struct smallDetail detail[3];
    bool thin;         /**< The details on one line: room for two heard */
    const char *note; /**< In place of the details, or NULL */
    color_t noteColour;
    const char *noteLabel; /**< Small above it: who wrote it, or NULL */
    uint32_t lo, hi;     /**< With a note: the range gone through, or 0 */
    const char *section; /**< Last heard, Last calls; NULL for none */
    const struct smallHeard *heard; /**< NULL: nothing yet */
    uint8_t nHeard; /**< How many there are */
};
void small_main(const struct smallMain *m);

/** Dual-Watch: one of its two frequencies */
struct smallSide {
    const char *badge;
    color_t badgeColour;
    bool picked;
    const char *place;
    const char *doing; /**< On the side tuned, else NULL */
    color_t doingColour;
    const char *name; /**< NULL: the frequency */
    uint32_t hz;
    color_t colour;
};
void small_side(int y, const struct smallSide *s);

/** A frequency from the left, its last two digits a size smaller */
void small_freq(int x, int baseline, fontSize_t font, uint32_t hz,
                color_t colour);
#endif

/** The row chosen in a list: white, its corners cut, or an outline while it
 * is edited. On any screen. */
void small_selected(point_t at, uint16_t h, color_t colour, bool full);

#ifdef __cplusplus
}
#endif

#endif /* UI_SMALL_H */
