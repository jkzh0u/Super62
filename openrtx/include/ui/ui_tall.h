/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef UI_TALL_H
#define UI_TALL_H

#include <stdbool.h>
#include <stdint.h>
#include "core/datatypes.h"
#include "core/graphics_scaled.h"
#include "interfaces/radio.h"
#include "ui/ui_default.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The default UI on a tall 240 x 320 screen (CONFIG_UI_TALL): the same
 * screens, keys and state, drawn in the panel's own pixels. The functions of
 * ui_main.c, ui_menu.c and ui_modes.c gather what to show as they do for a
 * small screen, and hand it to these.
 */

#define TALL_W 240
#define TALL_H 320
#define TALL_BAR_H 26                 /**< Status bar */
#define TALL_NAME_H 20 /**< A tool screen's name, below the status bar */
/** Footer, in the coordinates of a screen shifted below its name */
#define TALL_FOOT_Y (TALL_H - 24 - gfxFull_shifted())
#define TALL_LEFT 8                   /**< Text's margins */
#define TALL_RIGHT (TALL_W - 8)

extern const color_t tallBack;  /**< Behind everything */
extern const color_t tallMuted; /**< Grey text */
extern const color_t tallOff;   /**< Text of what can't be used */
extern const color_t tallRule;  /**< Lines between parts */
extern const color_t tallGreen; /**< Received */
extern const color_t tallBlue;  /**< The side not in use, calls */
extern const color_t tallTone;  /**< Tones */

/** Text a pixel heavier, as the status tag's */
void tall_bold(int x, int y, enum fullFont font, color_t colour,
               const char *text);

/**
 * A filled rectangle with its corners rounded.
 *
 * @param radius: 1 for bars, 2 for small things, 4 for rows and boxes.
 */
void tall_box(int x, int y, int w, int h, int radius, color_t colour);

/** The outline of one, black inside */
void tall_frame(int x, int y, int w, int h, color_t colour);

/** The row chosen in a list: white, or its outline while edited */
void tall_selected(int y, int h, bool edit);

/** Shorten a text to a width */
void tall_fit(char *text, enum fullFont font, int width);

/** A line across the screen */
void tall_rule(int y);

/** What the status bar shows */
struct tallStatus {
    const char *tag;
    color_t tagBg, tagText;
    const char *mode; /**< NULL for none */
    const char *time; /**< Without a note */
    const char *note;
    color_t noteColour;
    bool keyLock;
    bool privacy; /**< A key applies: a key among the icons */
    /* What else has an icon while it is on */
    bool gps, gpsFix; /**< The GPS, grey until it has a position */
    bool vox;
    bool scrambler;
    bool monitor; /**< The squelch is open */
    bool saving;  /**< A call is being saved */
};
void tall_status(const struct tallStatus *s);

/** The footer: what green and red do, NULL for nothing */
void tall_footer(const char *green, const char *red);

/** A short text in the middle of the footer drawn */
void tall_footerCentre(const char *text);

/** A screen's title. Lists below it use it to find their notes. */
void tall_title(color_t colour, const char *text);

typedef int (*tallEntry)(char *buf, uint8_t max_len, uint8_t index);

/** The line below a list, and what the row chosen does under it */
#define TALL_NOTE_Y 254

/**
 * A menu's rows below its title, with those this radio does not have yet
 * greyed out in their places, and a note on the selected one.
 *
 * @param value: NULL for a list of names.
 * @param edit: the selected row is being changed.
 */
void tall_list(uint8_t selected, tallEntry name, tallEntry value, bool edit);

/**
 * Signal meter where there is no block: a thin bar, a mark where the squelch
 * opens, the S level to its right.
 *
 * @param y: top of its row, 10 high.
 */
void tall_meter(int y, rssi_t rssi, uint8_t squelch, color_t colour,
                bool shown);

/**
 * The same bar as the bottom edge of a block, drawn after tall_block().
 *
 * @param y: the block's.
 * @param h: the block's.
 */
void tall_edge(int y, int h, rssi_t rssi, uint8_t squelch, color_t colour,
               bool shown);

/** The S level at the right end of a line, muted when quiet.
 * @return its width */
int tall_reading(int baseline, rssi_t rssi, color_t colour, bool shown);

/** S level as text */
void tall_sLevel(char *buf, size_t len, rssi_t rssi);

/** Page to change the squelch */
void tall_squelch(uint8_t level, rssi_t rssi);

/** One box of the shortcuts: see macroCell_t in ui_menu.c */
void tall_cell(uint8_t col, uint8_t row, uint8_t span, const char *key,
               const char *keyRight, const char *label, const char *value);

/**
 * A text, with the last two digits of a frequency in it (MHz with five
 * decimals) tiny.
 */
void tall_text(int x, int y, enum fullFont font, textAlign_t align,
               color_t colour, const char *text);

/** A frequency, its last two digits tiny. @return where it ends */
int tall_freq(int x, int y, enum fullFont font, uint32_t hz, color_t colour);

/** A number being typed in the middle of the main screen */
void tall_typing(const char *what, const char *digits, uint8_t missing);

/**
 * What a channel is set to: width, tones, shift, power. In ui_modes.c.
 *
 * @param colour: of all of them, NULL for their own.
 */
void _ui_tallPieces(int y, const channel_t *ch, const color_t *colour);

/** A row of two lines in a list: tall_row() */
struct tallRow {
    const char *left;
    color_t leftColour;
    const char *right; /**< NULL for nothing */
    color_t rightColour;
    const char *sub; /**< The small line below */
    color_t subColour;
    bool lock; /**< A padlock before the left text */
};
#define TALL_ROW_H 43 /**< Its height */
#define TALL_LIST_Y 34 /**< Where a list below a title starts */

void tall_row(int y, bool selected, const struct tallRow *r);

/** How many of these rows fit from y to the footer */
#define TALL_ROWS(y) ((TALL_FOOT_Y - (y)) / TALL_ROW_H)

/** The largest of the fonts down to 10 pt that a text fits a width in */
enum fullFont tall_largest(const char *text, enum fullFont from, int width);

/** Text in lines, broken between words, down to the footer */
void tall_wrap(int y, enum fullFont font, int pitch, color_t colour,
               const char *text);

/** A bar filled to a percentage */
void tall_progress(int y, unsigned percent, color_t colour);

extern const color_t tallBlock; /**< Behind what belongs together */

/**
 * The dark block behind a part of a main screen, drawn before what is on it.
 *
 * @param picked: outlined, for the one in use among several.
 */
void tall_block(int y, int h, bool picked);

/** The letter of a frequency watched, each in its own colour: filled for the
 * one picked, else its outline */
void tall_badge(int baseline, const char *letter, bool picked);

/** The title of a part without a block, a thin line after it */
void tall_section(int baseline, color_t colour, const char *title);

/** One detail of a channel: a small label and its value */
struct tallDetail {
    const char *label;
    const char *value;
    color_t colour; /**< Of the value: grey for what is off */
};
/** A frequency or a channel on a main screen, in a block of its own */
struct tallSide {
    const char *letter;  /**< Of its badge, NULL for none */
    bool picked;         /**< Its badge filled */
    bool outlined;       /**< The one in use of several */
    const char *mode;    /**< FM, Airband, DMR... NULL if on the status bar */
    const char *where;   /**< Channel number, VFO */
    const char *state;   /**< Listening, NULL for nothing */
    color_t stateColour;
    const char *name;    /**< Large, bold. NULL: the frequency */
    uint32_t hz;
    color_t colour;      /**< Of the name, or of the frequency */
    const char *who;     /**< In a call: who talks, NULL for none */
    const char *whom;    /**< And to whom, NULL if that is the name */
    /** What it is set to, below: up to four, then up to four small. The first
     * line starts with the frequency if there is a name */
    struct tallDetail line[2][4];
    const char *right[2]; /**< At their ends: a call's length */
    const char *zone;     /**< At the end of the last, NULL for none */
    bool zoneKeys;        /**< Left and right change it */
    color_t rightColour[2];
    rssi_t rssi;
    uint8_t squelch;     /**< The meter's mark, 0 for none */
    color_t meterColour;
    bool signal;         /**< rssi is this one's */
    int level;           /**< Sending: the microphone, 0 to 255, else -1 */
};

/** One, two or three of them share the screen */
enum tallShare { TALL_ONE, TALL_TWO, TALL_THREE };

/** @return the top of the one after it */
int tall_side(int y, enum tallShare share, const struct tallSide *s);

/** Height of the block with that many lines of three */
#define TALL_DETAILS_H(lines) (17 * (lines) + 6)

/**
 * Details in lines of three, on a block of their own. A label is left out
 * where its value needs the room.
 */
void tall_details(int y, const struct tallDetail *d, unsigned count);

/** What a key does on the main screen, for the guide */
struct tallKey {
    const char *key;   /**< Its name, NULL for the arrows */
    const char *label; /**< What it does, NULL for nothing now */
    color_t colour;    /**< Of the name: amber for one to hold */
};
#define TALL_GUIDE_COLS 4
#define TALL_GUIDE_H 41 /**< Height of its rows */

/** @return the guide's rows as set, 0 if it is off */
int tall_guideRows(void);

/** @return where the guide of that many rows starts, the footer for 0 */
int tall_guideTop(int rows);

/**
 * The guide to the keys at the bottom of a main screen, in rows of four.
 *
 * @param dim: none of them works now.
 */
void tall_guide(const struct tallKey *k, int rows, bool dim);

/*
 * What was heard last, below a main screen's blocks: the title, then rows as
 * far down as the guide leaves room.
 */
#define TALL_LAST_TITLE 16 /**< To the title's baseline */
#define TALL_LAST_FIRST 34 /**< To the first row's */
#define TALL_LAST_H 18     /**< From row to row */

/** @return if a row fits above the guide, from its baseline */
bool tall_lastFits(int y);

/** The stations heard last, from a row down to the guide */
void tall_heard(int y);

#ifdef __cplusplus
}
#endif

#endif /* UI_TALL_H */
