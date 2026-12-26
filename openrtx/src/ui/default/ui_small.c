/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>
#include "ui/ui_small.h"
#include "hwconfig.h"

#ifdef UI_SMALL
const color_t smallBack = { 8, 8, 8, 255 };
const color_t smallBlock = { 24, 24, 24, 255 };
const color_t smallMuted = { 150, 150, 150, 255 };
const color_t smallOff = { 88, 88, 88, 255 };
const color_t smallRule = { 72, 72, 72, 255 };

#define EDGE 2 /* From the screen's sides to a block */
#define PAD 6  /* From the screen's sides to the text in it */

static void small_rect(int x, int y, int w, int h, color_t colour)
{
    if (w <= 0 || h <= 0)
        return;
    point_t at = { (uint16_t)x, (uint16_t)y };
    gfx_drawRect(at, (uint16_t)w, (uint16_t)h, colour, true);
}

void small_box(int x, int y, int w, int h, uint8_t radius, color_t colour)
{
    /* How far the first rows are cut, from the outside in */
    static const uint8_t cuts[4][3] = {
        { 0, 0, 0 }, { 1, 0, 0 }, { 2, 1, 0 }, { 3, 1, 1 }
    };
    const uint8_t *cut = cuts[radius < 4 ? radius : 3];
    int n = 0;
    while (n < 3 && cut[n] != 0)
        n++;
    if (w < 2 * cut[0] + 1 || h < 2 * n + 1)
        n = 0;
    for (int i = 0; i < n; i++) {
        small_rect(x + cut[i], y + i, w - 2 * cut[i], 1, colour);
        small_rect(x + cut[i], y + h - 1 - i, w - 2 * cut[i], 1, colour);
    }
    small_rect(x, y + n, w, h - 2 * n, colour);
}

void small_block(int y, int h, bool picked)
{
    const int w = CONFIG_SCREEN_WIDTH - 2 * EDGE;
    if (picked) {
        small_box(EDGE, y, w, h, 3, smallOff);
        small_box(EDGE + 1, y + 1, w - 2, h - 2, 2, smallBlock);
    } else {
        small_box(EDGE, y, w, h, 3, smallBlock);
    }
}

/** A few letters at a time: gfx_getTextWidth() stops at the screen's width */
static int small_width(fontSize_t font, const char *text)
{
    char part[5];
    int width = 0;
    const size_t len = strlen(text);
    for (size_t i = 0; i < len; i += sizeof(part) - 1) {
        snprintf(part, sizeof(part), "%s", text + i);
        width += gfx_getTextWidth(font, part);
    }
    return width;
}

static void small_text(int x, int y, fontSize_t font, color_t colour,
                       const char *text)
{
    point_t at = { (uint16_t)(x < 0 ? 0 : x), (uint16_t)y };
    gfx_print(at, font, TEXT_ALIGN_LEFT, colour, "%s", text);
}

static void small_right(int y, fontSize_t font, color_t colour,
                        const char *text)
{
    small_text(CONFIG_SCREEN_WIDTH - PAD - small_width(font, text), y, font,
               colour, text);
}

/** Copy a text, cut to a width */
static void small_fit(char *out, size_t len, const char *text, fontSize_t font,
                      int width)
{
    snprintf(out, len, "%s", text);
    size_t n = strlen(out);
    while (n > 0 && small_width(font, out) > width)
        out[--n] = '\0';
}

void small_badge(int x, int y, const char *letter, color_t colour, bool picked)
{
    small_box(x, y, 11, 11, 2, colour);
    if (!picked)
        small_box(x + 1, y + 1, 9, 9, 1, smallBlock);
    const int w = small_width(FONT_SIZE_6PT, letter);
    small_text(x + (12 - w) / 2, y + 9, FONT_SIZE_6PT,
               picked ? color_black : colour, letter);
}

void small_section(int baseline, const char *title)
{
    const int x = PAD + small_width(FONT_SIZE_6PT, title) + 5;
    small_text(PAD, baseline, FONT_SIZE_6PT, smallMuted, title);
    small_rect(x, baseline - 3, CONFIG_SCREEN_WIDTH - PAD - x, 1, smallRule);
}

void small_details(int y, const struct smallDetail d[3])
{
    const int wide = (CONFIG_SCREEN_WIDTH - 2 * PAD) / 3;
    char t[24];

    small_block(y, 28, false);
    for (int i = 0; i < 3; i++) {
        const int x = PAD + i * (wide + 1);
        small_text(x, y + 9, FONT_SIZE_6PT, smallMuted, d[i].label);
        const fontSize_t font =
            (small_width(FONT_SIZE_8PT, d[i].value) <= wide - 3)
                ? FONT_SIZE_8PT : FONT_SIZE_6PT;
        small_fit(t, sizeof(t), d[i].value, font, wide - 3);
        small_text(x, y + 23, font, d[i].colour, t);
    }
}

void small_line(int y, const struct smallDetail d[3])
{
    const int room = CONFIG_SCREEN_WIDTH - 2 * PAD;
    const char *label[3] = { d[0].label, d[1].label, d[2].label };
    int wide, shown;

    /* Short of room the last label goes, then the first */
    for (int go = 2;; go -= 2) {
        wide = shown = 0;
        for (int i = 0; i < 3; i++) {
            if (d[i].value[0] == '\0')
                continue;
            shown++;
            if (label[i][0] != '\0')
                wide += small_width(FONT_SIZE_6PT, label[i]) + 4;
            wide += small_width(FONT_SIZE_6PT, d[i].value);
        }
        if (go < 0 || wide + 6 * (shown - 1) <= room)
            break;
        label[go] = "";
    }

    /* From one side to the other, the same space between them */
    const int gap = (shown > 1) ? (room - wide) / (shown - 1) : 0;
    int x = PAD;
    char t[24];
    small_block(y, SMALL_LINE_H, false);
    for (int i = 0; i < 3; i++) {
        if (d[i].value[0] == '\0')
            continue;
        if (label[i][0] != '\0') {
            small_text(x, y + 10, FONT_SIZE_6PT, smallMuted, label[i]);
            x += small_width(FONT_SIZE_6PT, label[i]) + 4;
        }
        small_fit(t, sizeof(t), d[i].value, FONT_SIZE_6PT,
                  CONFIG_SCREEN_WIDTH - PAD - x);
        small_text(x, y + 10, FONT_SIZE_6PT, d[i].colour, t);
        x += small_width(FONT_SIZE_6PT, t) + (gap > 4 ? gap : 4);
    }
}

void small_freq(int x, int baseline, fontSize_t font, uint32_t hz,
                color_t colour)
{
    char big[12], end[4];
    const fontSize_t tail = (font == FONT_SIZE_16PT)   ? FONT_SIZE_10PT :
                            (font >= FONT_SIZE_10PT)   ? FONT_SIZE_8PT :
                            (font >= FONT_SIZE_8PT)    ? FONT_SIZE_6PT :
                                                         FONT_SIZE_5PT;
    snprintf(big, sizeof(big), "%lu.%03lu", (unsigned long)(hz / 1000000),
             (unsigned long)(hz % 1000000 / 1000));
    snprintf(end, sizeof(end), "%02lu", (unsigned long)(hz % 1000 / 10));
    small_text(x, baseline, font, colour, big);
    small_text(x + small_width(font, big) + (font > FONT_SIZE_8PT ? 2 : 1),
               baseline, tail, colour, end);
}

/** The largest font a name fits a width in, down to 8 pt */
static fontSize_t small_largest(const char *text, fontSize_t from, int width)
{
    static const fontSize_t fonts[] = { FONT_SIZE_16PT, FONT_SIZE_12PT,
                                        FONT_SIZE_10PT, FONT_SIZE_8PT };
    for (size_t i = 0; i < sizeof(fonts) / sizeof(fonts[0]); i++)
        if (fonts[i] <= from && small_width(fonts[i], text) <= width)
            return fonts[i];
    return FONT_SIZE_8PT;
}

/**
 * The first line of a block: the badge, the place and what it is doing, then
 * the frequency on the right when the big line below is a name.
 */
static void small_head(int y, const char *badge, color_t badgeColour,
                       bool picked, const char *place, color_t placeColour,
                       const char *doing, color_t doingColour, uint32_t hz)
{
    char t[32];
    int x = PAD, right = CONFIG_SCREEN_WIDTH - PAD;

    if (badge != NULL) {
        small_badge(EDGE + 1, y + 1, badge, badgeColour, picked);
        x = EDGE + 1 + 11 + 4;
    }
    if (hz != 0) {
        snprintf(t, sizeof(t), "%lu.%03lu", (unsigned long)(hz / 1000000),
                 (unsigned long)(hz % 1000000 / 1000));
        right -= small_width(FONT_SIZE_6PT, t) + 1
               + small_width(FONT_SIZE_5PT, "00");
        small_freq(right, y + 9, FONT_SIZE_6PT, hz, smallMuted);
        right -= 5;
    }
    small_fit(t, sizeof(t), place, FONT_SIZE_6PT, right - x);
    small_text(x, y + 9, FONT_SIZE_6PT, placeColour, t);
    if (doing == NULL)
        return;
    x += small_width(FONT_SIZE_6PT, t) + 6;
    if (hz == 0)
        x = right - small_width(FONT_SIZE_6PT, doing);
    small_fit(t, sizeof(t), doing, FONT_SIZE_6PT, right - x);
    small_text(x, y + 9, FONT_SIZE_6PT, doingColour, t);
}

/** Who was heard, from whom and how long ago */
static void small_heardRow(int y, const struct smallHeard *h)
{
    char t[40];
    int right = CONFIG_SCREEN_WIDTH - PAD;
    small_right(y, FONT_SIZE_6PT, smallMuted, h->right);
    right -= small_width(FONT_SIZE_6PT, h->right) + 6;
    small_fit(t, sizeof(t), h->middle, FONT_SIZE_6PT, 64);
    right -= small_width(FONT_SIZE_6PT, t);
    small_text(right, y, FONT_SIZE_6PT, h->middleColour, t);
    small_fit(t, sizeof(t), h->left, FONT_SIZE_6PT, right - 6 - PAD);
    small_text(PAD, y, FONT_SIZE_6PT, h->leftColour, t);
}

void small_main(const struct smallMain *m)
{
    const int width = CONFIG_SCREEN_WIDTH - 2 * PAD;
    const int top = 18, mid = 58;
    char t[40];

    small_block(top, 38, false);
    small_head(top, m->badge, yellow_fab413, true, m->place, m->placeColour,
               m->doing, m->doingColour, (m->name != NULL) ? m->hz : 0);
    if (m->name != NULL) {
        const fontSize_t font = small_largest(m->name, FONT_SIZE_12PT, width);
        small_fit(t, sizeof(t), m->name, font, width);
        small_text(PAD, top + 30, font, m->colour, t);
    } else {
        small_freq(PAD - 1, top + 34, FONT_SIZE_16PT, m->hz, m->colour);
    }

    int high = 28;
    if (m->note == NULL && m->thin) {
        small_line(mid, m->detail);
        high = SMALL_LINE_H;
    } else if (m->note == NULL) {
        small_details(mid, m->detail);
    } else if (m->hi > m->lo) {
        /* What is gone through, and where in it */
        char a[12], b[12];
        const uint32_t hz = (m->hz < m->lo) ? m->lo
                          : (m->hz > m->hi) ? m->hi : m->hz;
        small_block(mid, 28, false);
        small_fit(t, sizeof(t), m->note, FONT_SIZE_6PT, width);
        small_text(PAD, mid + 9, FONT_SIZE_6PT, m->noteColour, t);
        _ui_shortMhz(a, sizeof(a), m->lo);
        _ui_shortMhz(b, sizeof(b), m->hi);
        snprintf(t, sizeof(t), "%s-%s", a, b);
        small_text(PAD, mid + 19, FONT_SIZE_6PT, smallMuted, t);
        small_rect(PAD, mid + 23, width, 3, smallRule);
        small_rect(PAD + (int)((uint64_t)(hz - m->lo) * (width - 4)
                               / (m->hi - m->lo)),
                   mid + 23, 4, 3, m->noteColour);
    } else {
        small_block(mid, 28, false);
        if (m->noteLabel != NULL)
            small_text(PAD, mid + 9, FONT_SIZE_6PT, smallMuted, m->noteLabel);
        small_fit(t, sizeof(t), m->note, FONT_SIZE_8PT, width);
        small_text(PAD, mid + (m->noteLabel != NULL ? 23 : 18), FONT_SIZE_8PT,
                   m->noteColour, t);
    }

    if (m->section == NULL)
        return;
    small_section(mid + high + 10, m->section);
    int y = mid + high + 23;
    if (m->heard == NULL || m->nHeard == 0) {
        small_text(PAD, y, FONT_SIZE_6PT, smallOff, "Nothing yet");
        return;
    }
    for (uint8_t i = 0; i < m->nHeard && y < UI_FOOTER_Y - 2; i++, y += 12)
        small_heardRow(y, &m->heard[i]);
}

void small_side(int y, const struct smallSide *s)
{
    const int width = CONFIG_SCREEN_WIDTH - 2 * PAD;
    char t[32];

    small_block(y, 38, s->picked);
    small_head(y, s->badge, s->badgeColour, s->picked, s->place, smallMuted,
               s->doing, s->doingColour, (s->name != NULL) ? s->hz : 0);
    if (s->name != NULL) {
        const fontSize_t font = small_largest(s->name, FONT_SIZE_12PT, width);
        small_fit(t, sizeof(t), s->name, font, width);
        small_text(PAD, y + 30, font, s->colour, t);
    } else {
        small_freq(PAD - 1, y + 34, FONT_SIZE_16PT, s->hz, s->colour);
    }
}
#endif /* UI_SMALL */

void small_selected(point_t at, uint16_t h, color_t colour, bool full)
{
#ifdef UI_SMALL
    const int w = CONFIG_SCREEN_WIDTH - 2 * EDGE;
    small_box(EDGE, at.y, w, h, 2, colour);
    if (!full)
        small_box(EDGE + 1, at.y + 1, w - 2, h - 2, 1, smallBack);
#else
    gfx_drawRect(at, CONFIG_SCREEN_WIDTH, h, colour, full);
#endif
}
