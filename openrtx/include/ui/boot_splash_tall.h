/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The start screen of CONFIG_BOOT_SPLASH_MAP for 240 x 320: a transit map and
 * a split-flap sign whose tiles flip into "SUPER 950", the boot message as a
 * station on the yellow route, the website and version in the footer. The map
 * and the sign's characters come from boot_splash_tall_art.h
 * (scripts/rt950/boot_splash.py).
 *
 * bootSplash_draw() lists the first frame; bootSplash_step() then moves the
 * flaps by the clock, a line of the sign at a time.
 *
 * Included by one file only.
 */

#ifndef BOOT_SPLASH_TALL_H
#define BOOT_SPLASH_TALL_H

#include "core/graphics.h"
#include "core/graphics_scaled.h"
#include "core/state.h"
#include "interfaces/delays.h"
#include "ui/boot_splash_tall_art.h"
#include "ui/ui_tall.h"
#include <math.h>
#include <stdbool.h>
#include <string.h>

#define SPLASH_FRAME_MS 15 /* Of either line of the sign */
#define SPLASH_FLIP_MS 150
#define SPLASH_HOLD_MS 600
#define SPLASH_CENTRE 138 /* Of the station with the message */
#define SPLASH_LINE 250   /* The yellow route */

_Static_assert(SPLASH_ART_BAND == GFX_BAND_ROWS, "run boot_splash.py again");

typedef struct {
    int16_t x, y;
    uint8_t w, h;
    bool large;      /* Yellow digits, not white letters */
    uint16_t start;  /* ms until its first flip */
    const char *seq; /* What it shows in turn, the last one stays */
} splashTile_t;

static const splashTile_t splash_tiles[] = {
    { 20, 72, 37, 60, false, 0, " JRS" },
    { 61, 72, 37, 60, false, 60, " KBU" },
    { 102, 72, 37, 60, false, 120, " ZTP" },
    { 143, 72, 37, 60, false, 180, " FDE" },
    { 184, 72, 37, 60, false, 240, " AKR" },
    { 37, 139, 52, 74, true, 120, " 0369" },
    { 94, 139, 52, 74, true, 180, " 2715" },
    { 151, 139, 52, 74, true, 240, " 4860" },
};

#define SPLASH_TILES (sizeof(splash_tiles) / sizeof(splash_tiles[0]))

static long long splash_start;
static int splash_ms;       /* What the frame shows */
static int16_t splash_half; /* Half the message's station; 0 without one */

static uint16_t _splash_565(unsigned r, unsigned g, unsigned b)
{
    return (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3);
}

/* A row of a tile at rest showing c, darkened to shade / 256 */
static void _splash_face(const splashTile_t *t, char c, int y, int shade,
                         uint16_t *out)
{
    const int cap = t->large ? SPLASH_LARGE_CAP : SPLASH_SMALL_CAP;
    const char *chars = t->large ? splash_largeChars : splash_smallChars;
    const char *at = (c == ' ') ? NULL : strchr(chars, c);
    const int row = y - (t->h - cap) / 2;
    const uint8_t *g = NULL;
    if (at != NULL && row >= 0 && row < cap)
        g = t->large
              ? &splash_large[splash_largeRows[at - chars][row]]
              : &splash_small[splash_smallRows[at - chars][row]];

    /* The lower half is a little darker, the hinge between them darkest */
    int r = 62, gr = 65, b = 74;
    if (y >= t->h / 2) {
        r = 52;
        gr = 55;
        b = 63;
    }
    const int ink[3] = { t->large ? 248 : 255, t->large ? 196 : 255,
                         t->large ? 20 : 255 };
    if (y == t->h / 2)
        shade = shade * 5 / 8;
    /* A colour for each of the 16 coverages */
    uint16_t mix[16];
    for (int i = 0; i < 16; i++)
        mix[i] =
            _splash_565((unsigned)((r + (ink[0] - r) * i / 15) * shade) >> 8,
                        (unsigned)((gr + (ink[1] - gr) * i / 15) * shade) >> 8,
                        (unsigned)((b + (ink[2] - b) * i / 15) * shade) >> 8);
    for (int x = 0; x < t->w;) {
        const uint8_t run = g == NULL ? 0xf0 : *g++;
        for (int n = (run >> 4) + 1; n > 0 && x < t->w; n--)
            out[x++] = mix[run & 15];
    }
}

/* A row of a tile at the time shown */
static void _splash_tileRow(const splashTile_t *t, int y, uint16_t *out)
{
    const int last = (int)strlen(t->seq) - 1;
    const int since = splash_ms > t->start ? splash_ms - t->start : 0;
    const int s = since / SPLASH_FLIP_MS;
    if (s >= last || since % SPLASH_FLIP_MS == 0) {
        _splash_face(t, t->seq[s < last ? s : last], y, 256, out);
        return;
    }

    /* A flap falls from a to b, p from 0 to 1 */
    const char a = t->seq[s], b = t->seq[s + 1];
    const float p = (float)(since % SPLASH_FLIP_MS) / SPLASH_FLIP_MS;
    const float c = cosf(p * 3.14159265f);
    const int half = t->h / 2;
    int edge = -1;
    if (p < 0.5f) {
        /* The old top half, towards the hinge */
        int n = (int)((float)half * c + 0.5f);
        if (n < 1)
            n = 1;
        const int top = half - n;
        if (y < top)
            _splash_face(t, b, y, 256, out);
        else if (y == top)
            edge = 155;
        else if (y < half)
            _splash_face(t, a, (2 * (y - top) + 1) * half / (2 * n),
                         256 - (int)(180.0f * p), out);
        else /* What was there, in the flap's shadow */
            _splash_face(t, a, y, y <= half + top / 2 ? 140 : 256, out);
    } else {
        /* The new bottom half swings down past it */
        const int low = t->h - half;
        int n = (int)((float)low * -c + 0.5f);
        if (n < 1)
            n = 1;
        if (y < half)
            _splash_face(t, b, y, 256, out);
        else if (y == half + n - 1 && n < low)
            edge = 175;
        else if (y < half + n)
            _splash_face(t, b, half + (2 * (y - half) + 1) * low / (2 * n),
                         115 + (int)(141.0f * (2.0f * p - 1.0f)), out);
        else
            _splash_face(t, a, y, 180, out);
    }
    if (edge >= 0)
        for (int x = 0; x < t->w; x++)
            out[x] = _splash_565((unsigned)edge, (unsigned)edge + 5,
                                 (unsigned)edge + 18);
}

/* The map and the sign, a band at a time */
static void _splash_paint(void)
{
    uint16_t row[GFX_SCALED_WIDTH];
    const int top = gfxFull_bandTop();
    const uint8_t *run = &splash_runs[splash_starts[top / SPLASH_ART_BAND]];
    int left = 0;
    uint16_t colour = 0;

    for (int y = top; y < top + SPLASH_ART_BAND; y++) {
        for (int x = 0; x < GFX_SCALED_WIDTH;) {
            if (left == 0) {
                const uint8_t *p = splash_palette[run[1]];
                colour = _splash_565(p[0], p[1], p[2]);
                left = run[0];
                run += 2;
            }
            int n = GFX_SCALED_WIDTH - x;
            if (n > left)
                n = left;
            left -= n;
            for (; n > 0; n--)
                row[x++] = colour;
        }
        for (size_t i = 0; i < SPLASH_TILES; i++) {
            const splashTile_t *t = &splash_tiles[i];
            if (y >= t->y && y < t->y + t->h)
                _splash_tileRow(t, y - t->y, &row[t->x]);
        }
        /* The message's station: white with a yellow rim, its ends round */
        const int dy = y - SPLASH_LINE;
        for (int rim = 0; rim < 2 && splash_half > 0; rim++) {
            const int r = 12 - 2 * rim;
            if (dy < -r || dy > r)
                break;
            const int in = r - (int)(sqrtf((float)(r * r - dy * dy)) + 0.5f);
            const int hw = splash_half - 2 * rim - in;
            for (int x = SPLASH_CENTRE - hw; x <= SPLASH_CENTRE + hw; x++)
                row[x] = rim ? 0xffff : _splash_565(240, 184, 10);
        }
        gfxFull_pixels(0, y, GFX_SCALED_WIDTH, row);
    }
}

/** The first frame, the tiles still blank; not shown until gfx_render(). */
static void bootSplash_draw(const char *version)
{
    char text[40];

    splash_start = 0;
    splash_ms = 0;
    splash_half = 0;
    gfx_clearScreen();
    gfxFull_paint(0, GFX_SCALED_HEIGHT, _splash_paint);

    strncpy(text, state.settings.bootMsg, sizeof(text) - 1);
    text[sizeof(text) - 1] = '\0';
    tall_fit(text, FULL_8PT, 170);
    if (text[0] != '\0') {
        splash_half = (int16_t)(gfxFull_width(FULL_8PT, text) / 2 + 11);
        gfxFull_text(SPLASH_CENTRE, SPLASH_LINE + 6, FULL_8PT,
                     TEXT_ALIGN_CENTER, (color_t){ 24, 26, 34, 255 }, text);
    }

    if (strncmp(version, "super62-", 8) == 0)
        version += 8;
    strncpy(text, version, sizeof(text) - 1);
    text[sizeof(text) - 1] = '\0';
    char *dash; /* The parts after the last dash go until it fits */
    while (gfxFull_width(FULL_8PT, text) > 130
           && (dash = strrchr(text, '-')) != NULL)
        *dash = '\0';
    tall_fit(text, FULL_8PT, 130);
    gfxFull_text(TALL_LEFT, 312, FULL_8PT, TEXT_ALIGN_LEFT, color_white,
                 "jkzhou.ca");
    gfxFull_text(TALL_RIGHT, 312, FULL_8PT, TEXT_ALIGN_RIGHT,
                 (color_t){ 160, 166, 180, 255 }, text);
}

/**
 * Show what the clock has reached. The clock starts at the first call.
 *
 * @return true once the flaps have come to rest.
 */
static bool bootSplash_step(void)
{
    int end = 0;
    for (size_t i = 0; i < SPLASH_TILES; i++) {
        const splashTile_t *t = &splash_tiles[i];
        const int e = t->start + ((int)strlen(t->seq) - 1) * SPLASH_FLIP_MS;
        if (e > end)
            end = e;
    }
    if (splash_ms >= end)
        return true;

    if (splash_start == 0)
        splash_start = getTick();
    int now = (int)(getTick() - splash_start);
    if (now > end)
        now = end;
    if (now < splash_ms + SPLASH_FRAME_MS && now < end)
        return false;
    splash_ms = now;
    if (now >= end) {
        gfx_render();
        return true;
    }
    /* A line of the sign in turn: the startup sound waits for this, and has
     * 30 ms of it to spare */
    static bool lower;
    const splashTile_t *t = &splash_tiles[lower ? SPLASH_TILES - 1 : 0];
    lower = !lower;
    gfx_renderRows((uint8_t)(t->y * 2 / 3),
                   (uint8_t)((t->y + t->h + 2) * 2 / 3));
    return false;
}

#endif /* BOOT_SPLASH_TALL_H */
