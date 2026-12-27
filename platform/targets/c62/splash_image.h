/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SPLASH_IMAGE_H
#define SPLASH_IMAGE_H

/* Start screen logo, 36 x 36, one character per pixel ('.' transparent),
 * drawn at 2x by ui_drawSplashScreen(). Colours in splashImageColors. */
#define SPLASH_IMG_W 36
#define SPLASH_IMG_H 36

static const char splashImageRows[SPLASH_IMG_H][SPLASH_IMG_W + 1] = {
    "....................................",
    "....................................",
    "....................................",
    "............................K.......",
    "............................K.......",
    "............................K.......",
    "............................K.......",
    "............................K.......",
    "............................K.......",
    "............................K.......",
    "...........................KKKKK....",
    "...........................KUUUK....",
    "...........................KUUUK....",
    ".............RRRRRRRR...SSSKKKKK....",
    ".............RRRRRRRR...SSSKGKRK....",
    "............RRRRRRRRRRRRRRSKKKKK....",
    "............NNNNTTTTKTT.RRRKgggK....",
    "............NNNNTTTTKTT.RRRKgggK....",
    "..........NNTNNTTTTTKTTTTTRKKKKK....",
    "..........NNTNNNTTTTTKKTTTRRR.......",
    "..........NNTNNNTTTTTKKTTTTRR.......",
    "..........NNNTTTTTTTKKKKKKRR........",
    "..........NNNTTTTTTTKKKKKKRR........",
    ".............TTTTTTTTTTTRRRR........",
    "....SSSSRRRRRRROORRRROORRRR...NN....",
    "....SSSSRRRRRRROORRRROORRRR...NN....",
    "....SSSSRRRRRRRRRUOORRRRRO....NNN...",
    "............RRRROOOOOOOOOOOOONNN....",
    "............RRRROOOOOOOYOOOONNN.....",
    ".............OOOOOYYOOOOOOOONNN.....",
    "..........NNNOOOOOYYOOOOOOOONNN.....",
    "..........NNNOOOOOOOOOOOOOOONNN.....",
    "........NNNNNOOOOOOOOOO.............",
    "........NNNNNOOOOOOOOOO.............",
    "........NNNN........................",
    "....................................",
};

static const struct {
    char c;
    uint8_t r, g, b;
} splashImageColors[] = {
    {'K', 0, 0, 0},      {'U', 60, 118, 187}, {'R', 238, 9, 9},
    {'S', 214, 190, 130}, {'G', 55, 203, 25},  {'g', 30, 30, 30},
    {'N', 104, 50, 3},   {'T', 218, 185, 124}, {'O', 8, 85, 152},
    {'Y', 235, 246, 7},
};

/* Local boot screen (this file is never committed): the character on the
 * left, the name, website and author on the right, the version in a notch */
#include <stdio.h>
#include <string.h>

static void _ui_splashText(point_t p, fontSize_t size, color_t c,
                           const char *str)
{
    static const color_t shadow = {30, 30, 70, 255};
    point_t s = {(uint16_t)(p.x + 1), (uint16_t)(p.y + 1)};
    gfx_print(s, size, TEXT_ALIGN_LEFT, shadow, "%s", str);
    gfx_print(p, size, TEXT_ALIGN_LEFT, c, "%s", str);
}

static void _ui_drawSplashImage(void)
{
    static const color_t red = {240, 64, 56, 255};
    static const color_t site = {255, 120, 110, 255};
    static const color_t sky = {130, 228, 255, 255};
    static const color_t cloud = {255, 255, 255, 255};
    static const color_t cloudLo = {205, 240, 255, 255};
    static const color_t grass = {90, 190, 30, 255};
    static const color_t grassDark = {40, 125, 20, 255};
    static const color_t dirtA = {232, 168, 48, 255};
    static const color_t dirtB = {190, 112, 24, 255};
    static const color_t dirtC = {150, 82, 16, 255};
    static const color_t notch = {64, 36, 10, 255};
    static const color_t verCol = {240, 214, 160, 255};
    const uint16_t W = CONFIG_SCREEN_WIDTH;
    const uint16_t H = CONFIG_SCREEN_HEIGHT;
    const uint16_t scale = 2;
    const uint16_t ground = H - 44;
    const uint16_t bx = 4;
    const uint16_t by = ground - 35 * scale;

    gfx_drawRect((point_t){0, 0}, W, ground, sky, true);
    static const uint16_t clouds[][3] = {{96, 2, 4}, {8, 4, 3}};
    for(size_t i = 0; i < sizeof(clouds) / sizeof(clouds[0]); i++)
    {
        uint16_t cx = clouds[i][0], cy = clouds[i][1], n = clouds[i][2];
        uint16_t w = n * 8;
        gfx_drawRect((point_t){cx, (uint16_t)(cy + 4)}, w, 8, cloud, true);
        gfx_drawRect((point_t){(uint16_t)(cx + 4), cy}, (uint16_t)(w - 12), 4,
                     cloud, true);
        gfx_drawRect((point_t){(uint16_t)(cx + 4), (uint16_t)(cy + 12)},
                     (uint16_t)(w - 8), 2, cloudLo, true);
    }

    gfx_drawRect((point_t){0, ground}, W, 4, grass, true);
    for(uint16_t x = 0; x < W; x += 8)
    {
        gfx_drawRect((point_t){x, (uint16_t)(ground + 4)}, 8, 2, grassDark,
                     true);
        gfx_drawRect((point_t){(uint16_t)(x + 1), (uint16_t)(ground + 6)}, 4,
                     (x & 8) ? 4 : 2, grassDark, true);
    }
    gfx_drawRect((point_t){0, (uint16_t)(ground + 10)}, W,
                 (uint16_t)(H - ground - 10), dirtA, true);
    for(uint16_t y = ground + 14, k = 0; y < H; y += 12, k++)
    {
        gfx_drawRect((point_t){0, (uint16_t)(y + 6)}, W, 4, dirtB, true);
        for(uint16_t x = (k & 1) ? 14 : 2; x < W; x += 28)
        {
            gfx_drawRect((point_t){x, y}, 10, 4, dirtC, true);
            gfx_drawRect((point_t){(uint16_t)(x + 14), (uint16_t)(y + 8)}, 3,
                         3, dirtC, true);
        }
    }

    for(uint16_t y = 0; y < SPLASH_IMG_H; y++)
    {
        for(uint16_t x = 0; x < SPLASH_IMG_W; x++)
        {
            char ch = splashImageRows[y][x];
            if(ch == '.') continue;
            for(size_t i = 0; i < sizeof(splashImageColors)
                                  / sizeof(splashImageColors[0]); i++)
            {
                if(splashImageColors[i].c != ch) continue;
                /* The pixels of a colour beside each other, in one go */
                uint16_t run = 1;
                while(splashImageRows[y][x + run] == ch) run++;
                color_t col = {splashImageColors[i].r, splashImageColors[i].g,
                               splashImageColors[i].b, 255};
                point_t at = {(uint16_t)(bx + x * scale),
                              (uint16_t)(by + y * scale)};
                gfx_drawRect(at, (uint16_t)(run * scale), scale, col, true);
                x += run - 1;
                break;
            }
        }
    }

    const uint16_t left = bx + SPLASH_IMG_W * scale + 4;
    const uint16_t width = W - left - 2;
    const uint16_t cx = left + width / 2;
    fontSize_t big = FONT_SIZE_16PT;
    while(big > FONT_SIZE_5PT && gfx_getTextWidth(big, "Super" CONFIG_SPLASH_NUMBER) > width)
        big--;
    fontSize_t small = FONT_SIZE_8PT;
    while(small > FONT_SIZE_5PT
          && gfx_getTextWidth(small, "Jackson Zhou") > width)
        small--;
    const uint16_t hb = gfx_getFontHeight(big);
    const uint16_t hs = gfx_getFontHeight(small);
    uint16_t w1 = gfx_getTextWidth(big, "Super");
    uint16_t w2 = gfx_getTextWidth(big, CONFIG_SPLASH_NUMBER);
    uint16_t x = (uint16_t)(cx - (w1 + w2) / 2);
    uint16_t y = (H - 128) / 2 + 20 + hb;
    _ui_splashText((point_t){x, y}, big, red, "Super");
    _ui_splashText((point_t){(uint16_t)(x + w1), y}, big, color_white,
                   CONFIG_SPLASH_NUMBER);
    gfx_drawRect((point_t){(uint16_t)(cx - 22), (uint16_t)(y + 6)}, 44, 2,
                 red, true);
    y += 9;
    y += hs + 4;
    _ui_splashText((point_t){(uint16_t)(cx - gfx_getTextWidth(small,
                             "jkzhou.ca") / 2), y}, small, site, "jkzhou.ca");
    y += hs + 4;
    _ui_splashText((point_t){(uint16_t)(cx - gfx_getTextWidth(small,
                             "Jackson Zhou") / 2), y}, small, color_white,
                   "Jackson Zhou");

    /* General > Boot message: its own line on the ground, over the notch */
    if(state.settings.bootMsg[0] != '\0')
    {
        static const color_t amber = {255, 214, 90, 255};
        char msg[sizeof(state.settings.bootMsg)];
        snprintf(msg, sizeof(msg), "%s", state.settings.bootMsg);
        fontSize_t mf = FONT_SIZE_8PT;
        while(mf > FONT_SIZE_5PT && gfx_getTextWidth(mf, msg) > W - 8)
            mf--;
        _ui_splashText((point_t){(uint16_t)((W - gfx_getTextWidth(mf, msg))
                                            / 2),
                                 (uint16_t)(H - 20)},
                       mf, amber, msg);
    }

    gfx_drawRect((point_t){22, (uint16_t)(H - 14)}, (uint16_t)(W - 44), 14,
                 notch, true);
    gfx_drawRect((point_t){26, (uint16_t)(H - 16)}, (uint16_t)(W - 52), 2,
                 notch, true);
#ifdef GIT_VERSION
    char ver[40];
    const char *gv = GIT_VERSION;
    if(strncmp(gv, "super62-", 8) == 0) gv += 8;
    snprintf(ver, sizeof(ver), "%s", gv);
    char *dash;
    while(gfx_getTextWidth(FONT_SIZE_6PT, ver) > W - 56
          && (dash = strrchr(ver, '-')) != NULL)
        *dash = '\0';
    gfx_print((point_t){0, (uint16_t)(H - 3)}, FONT_SIZE_6PT,
              TEXT_ALIGN_CENTER, verCol, "%s", ver);
#endif
}

#endif /* SPLASH_IMAGE_H */
