/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The boot splash of CONFIG_BOOT_SPLASH_MAP: a transit map, a split-flap sign
 * whose tiles flip into "SUPER 62", the boot message as a station on the
 * yellow route, and the website and version in the footer. The still parts
 * come from boot_splash_art.h (scripts/c62/boot_splash.py).
 *
 * bootSplash_draw() writes the first frame into the framebuffer;
 * bootSplash_step() then moves the flaps by the clock and shows the rows of
 * the sign only, so nothing else on the screen is touched.
 *
 * Included by one file only.
 */

#ifndef BOOT_SPLASH_H
#define BOOT_SPLASH_H

#include "core/graphics.h"
#include "core/state.h"
#include "interfaces/delays.h"
#include "ui/boot_splash_art.h"
#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <string.h>

#define SPLASH_FRAME_MS 30
#define SPLASH_FLIP 5    /* Frames a flip takes */
#define SPLASH_HOLD_MS 500
#define SPLASH_CENTRE 88 /* Of the sign and the station under it */
#define SPLASH_LINE 97   /* The yellow route */

typedef struct {
    int16_t x, y;
    uint8_t w, h, k;   /* Tile size, glyph scale */
    uint8_t yellow;
    uint8_t start;     /* Frame of its first flip */
    const char *seq;   /* What it shows in turn, the last one stays */
} splashTile_t;

static const splashTile_t splash_tiles[] = {
    { 39, 14, 18, 28, 3, 0, 0, " JRS" },
    { 59, 14, 18, 28, 3, 0, 2, " MBU" },
    { 79, 14, 18, 28, 3, 0, 4, " ZTP" },
    { 99, 14, 18, 28, 3, 0, 6, " WDE" },
    { 119, 14, 18, 28, 3, 0, 8, " AKR" },
    { 65, 45, 22, 33, 4, 1, 4, " 03856" },
    { 89, 45, 22, 33, 4, 1, 6, " 59172" },
};

#define SPLASH_TILES (sizeof(splash_tiles) / sizeof(splash_tiles[0]))

static long long splash_start;
static int splash_shown;

static color_t _splash_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    return (color_t){ r, g, b, 255 };
}

static const uint8_t *_splash_glyph(char c)
{
    const char *p = c ? strchr(splash_chars, toupper((unsigned char)c)) : NULL;
    if (p == NULL)
        p = strchr(splash_chars, '?');
    return splash_glyphs[p - splash_chars];
}

static int _splash_textWidth(const char *s, int gap)
{
    int n = (int)strlen(s);
    return n ? n * (5 + gap) - gap : 0;
}

static void _splash_text(int x, int y, const char *s, color_t c, int gap)
{
    for (; *s != '\0'; s++, x += 5 + gap) {
        const uint8_t *g = _splash_glyph(*s);
        for (int col = 0; col < 5; col++)
            for (int row = 0; row < 7; row++)
                if (g[col] & (1 << row))
                    gfx_setPixel((point_t){ (int16_t)(x + col),
                                            (int16_t)(y + row) }, c);
    }
}

/* One pixel of a tile at rest */
static color_t _splash_face(const splashTile_t *t, char c, int x, int y)
{
    int col = x - (t->w - 5 * t->k) / 2;
    int row = y - (t->h - 7 * t->k) / 2;
    if (c != ' ' && col >= 0 && col < 5 * t->k && row >= 0 && row < 7 * t->k
        && (_splash_glyph(c)[col / t->k] & (1 << (row / t->k))))
        return t->yellow ? _splash_rgb(248, 196, 20)
                         : _splash_rgb(255, 255, 255);
    return _splash_rgb(56, 59, 68);
}

static color_t _splash_shade(color_t c, float f)
{
    return _splash_rgb((uint8_t)(c.r * f), (uint8_t)(c.g * f),
                       (uint8_t)(c.b * f));
}

/* One pixel of a flap falling from a to b, p from 0 to 1 */
static color_t _splash_flap(const splashTile_t *t, char a, char b, float p,
                            int x, int y)
{
    const int half = t->h / 2;
    if (p <= 0.0f)
        return _splash_face(t, a, x, y);

    const float c = cosf(p * 3.14159265f);
    if (p < 0.5f) {
        /* The old top half falls towards the hinge */
        int n = (int)(half * c + 0.5f);
        if (n < 1)
            n = 1;
        const int top = half - n;
        if (y < half) {
            if (y < top)
                return _splash_face(t, b, x, y);
            if (y == top)
                return _splash_rgb(150, 156, 170);
            return _splash_shade(
                _splash_face(t, a, x, (2 * (y - top) + 1) * half / (2 * n)),
                1.0f - 0.7f * p);
        }
        color_t under = _splash_face(t, a, x, y);
        return (y <= half + top / 2) ? _splash_shade(under, 0.55f) : under;
    }

    /* The new bottom half swings down past it */
    const int low = t->h - half;
    int n = (int)(low * -c + 0.5f);
    if (n < 1)
        n = 1;
    if (y < half)
        return _splash_face(t, b, x, y);
    if (y == half + n - 1)
        return _splash_rgb(170, 176, 190);
    if (y < half + n)
        return _splash_shade(
            _splash_face(t, b, x, half + (2 * (y - half) + 1) * low / (2 * n)),
            0.45f + 0.55f * (2.0f * p - 1.0f));
    return _splash_shade(_splash_face(t, a, x, y), 0.7f);
}

static void _splash_drawTile(const splashTile_t *t, int frame)
{
    const int last = (int)strlen(t->seq) - 1;
    const int u = frame > t->start ? frame - t->start : 0;
    const int s = u / SPLASH_FLIP;
    const float p = (float)(u % SPLASH_FLIP) / SPLASH_FLIP;
    /* Just landed: brighter for a frame, then a pixel low for one */
    const int landed = s >= last ? u - last * SPLASH_FLIP : -1;
    const int drop = landed == 1 ? 1 : 0;

    for (int y = 0; y <= t->h; y++) {
        for (int x = 0; x < t->w; x++) {
            color_t c = _splash_rgb(20, 21, 24); /* The plate */
            const int ty = y - drop;
            if (ty >= 0 && ty < t->h) {
                if (s >= last) {
                    c = _splash_face(t, t->seq[last], x, ty);
                    if (landed == 0) {
                        c.r = c.r > 221 ? 255 : c.r + 34;
                        c.g = c.g > 221 ? 255 : c.g + 34;
                        c.b = c.b > 221 ? 255 : c.b + 34;
                    }
                } else {
                    c = _splash_flap(t, t->seq[s], t->seq[s + 1], p, x, ty);
                    if (p > 0.0f) {
                        /* A faint trail of where the flap just was */
                        color_t was = _splash_flap(t, t->seq[s], t->seq[s + 1],
                                                   p - 0.09f, x, ty);
                        c.r = (uint8_t)((c.r * 7 + was.r * 3) / 10);
                        c.g = (uint8_t)((c.g * 7 + was.g * 3) / 10);
                        c.b = (uint8_t)((c.b * 7 + was.b * 3) / 10);
                    }
                }
            }
            gfx_setPixel((point_t){ (int16_t)(t->x + x), (int16_t)(t->y + y) },
                         c);
        }
    }
}

static int _splash_frames(void)
{
    int total = 0;
    for (size_t i = 0; i < SPLASH_TILES; i++) {
        const splashTile_t *t = &splash_tiles[i];
        int end = t->start + ((int)strlen(t->seq) - 1) * SPLASH_FLIP;
        if (end > total)
            total = end;
    }
    return total + 3;
}

/* A bar with round ends, centred on SPLASH_CENTRE and on the yellow route */
static void _splash_capsule(int hw, int hh, color_t c)
{
    for (int y = -hh; y <= hh; y++) {
        const int in = hh - (int)(sqrtf((float)(hh * hh - y * y)) + 0.5f);
        for (int x = -hw + in; x <= hw - in; x++)
            gfx_setPixel((point_t){ (int16_t)(SPLASH_CENTRE + x),
                                    (int16_t)(SPLASH_LINE + y) }, c);
    }
}

/* The owner's text as a station on the yellow route; none: the route alone */
static void _splash_station(const char *msg)
{
    if (msg[0] == '\0')
        return;
    const int w = _splash_textWidth(msg, 2);
    const int hw = w / 2 + 6;
    _splash_capsule(hw, 6, _splash_rgb(240, 184, 10));
    _splash_capsule(hw - 1, 5, _splash_rgb(255, 255, 255));
    _splash_text(SPLASH_CENTRE - w / 2, SPLASH_LINE - 3, msg,
                 _splash_rgb(24, 26, 34), 2);
}

/* The website on the left, the version on the right: without the name before
 * it, and its parts after the last dash dropped until it fits */
static void _splash_footer(const char *version)
{
    char ver[32];
    if (strncmp(version, "super62-", 8) == 0)
        version += 8;
    strncpy(ver, version, sizeof(ver) - 1);
    ver[sizeof(ver) - 1] = '\0';
    const int room = CONFIG_SCREEN_WIDTH - 7 - 7 - 8
                   - _splash_textWidth("jkzhou.ca", 1);
    char *dash;
    while (_splash_textWidth(ver, 1) > room
           && (dash = strrchr(ver, '-')) != NULL)
        *dash = '\0';
    while (_splash_textWidth(ver, 1) > room)
        ver[strlen(ver) - 1] = '\0';

    const int y = CONFIG_SCREEN_HEIGHT - 10;
    _splash_text(7, y, "jkzhou.ca", _splash_rgb(255, 255, 255), 1);
    _splash_text(CONFIG_SCREEN_WIDTH - 7 - _splash_textWidth(ver, 1), y, ver,
                 _splash_rgb(160, 166, 180), 1);
}

/** The first frame, the tiles still blank; not shown until gfx_render(). */
static void bootSplash_draw(const char *version)
{
    int16_t x = 0, y = 0;
    for (size_t i = 0; i < sizeof(splash_runs); i += 2) {
        const uint8_t *p = splash_palette[splash_runs[i + 1]];
        const color_t c = _splash_rgb(p[0], p[1], p[2]);
        for (int n = splash_runs[i]; n > 0; n--) {
            gfx_setPixel((point_t){ x, y }, c);
            if (++x == CONFIG_SCREEN_WIDTH) {
                x = 0;
                y++;
            }
        }
    }
    for (size_t i = 0; i < SPLASH_TILES; i++)
        _splash_drawTile(&splash_tiles[i], 0);
    _splash_station(state.settings.bootMsg);
    _splash_footer(version);

    splash_start = 0;
    splash_shown = 0;
}

/**
 * Show the frame the clock has reached. The clock starts at the first call.
 *
 * @return true once the flaps have come to rest.
 */
static bool bootSplash_step(void)
{
    const int frames = _splash_frames();
    if (splash_shown >= frames)
        return true;

    if (splash_start == 0)
        splash_start = getTick();
    int frame = 1 + (int)((getTick() - splash_start) / SPLASH_FRAME_MS);
    if (frame > frames)
        frame = frames;
    if (frame == splash_shown)
        return false;
    splash_shown = frame;

    for (size_t i = 0; i < SPLASH_TILES; i++)
        _splash_drawTile(&splash_tiles[i], frame);

    const splashTile_t *first = &splash_tiles[0];
    const splashTile_t *low = &splash_tiles[SPLASH_TILES - 1];
    gfx_renderRows((uint8_t)first->y, (uint8_t)(low->y + low->h + 1));
    return frame >= frames;
}

#endif /* BOOT_SPLASH_H */
