/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include "core/graphics.h"
#include "core/graphics_scaled.h"
#include "fonts/scaled_fonts.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define W GFX_SCALED_WIDTH
#define H GFX_SCALED_HEIGHT
#define BANDS ((H + GFX_BAND_ROWS - 1) / GFX_BAND_ROWS)

static uint16_t band[W * GFX_BAND_ROWS] __attribute__((aligned(4)));
static uint32_t sent[BANDS]; /* Hash of what the panel shows; 0 unknown */
static int16_t bandTop, bandEnd;
/* What a screen draws is moved down by shiftY (gfxFull_shift()); paintY is
 * that of the rows a function is drawing */
static int16_t shiftY, paintY;

/* An item of the list, read */
typedef struct {
    uint8_t type;
    int16_t x, y;   /* Rectangle, pixels, text (baseline), line start, centre */
    int16_t x1, y1; /* Line end */
    uint16_t w, h;  /* h: the radius of a circle */
    uint8_t fill;
    uint8_t font;
    uint8_t align;
    int16_t clipTop, clipBottom;
    uint16_t maxX;
    color_t colour;
    uint8_t n;
    const uint8_t *chars;
    void (*paint)(void);
} item_t;

static int16_t get16(const uint8_t *p)
{
    return (int16_t)(p[0] | (p[1] << 8));
}

static color_t getColour(const uint8_t *p)
{
    return (color_t){ p[0], p[1], p[2], p[3] };
}

/* @return the item's length, 0 at the end */
static size_t readItem(const uint8_t *p, size_t left, item_t *it)
{
    if (left == 0)
        return 0;
    it->type = p[0];
    it->x = get16(&p[1]);
    it->y = get16(&p[3]);
    switch (p[0]) {
        case GFX_DL_RECT:
            it->w = (uint16_t)get16(&p[5]);
            it->h = (uint16_t)get16(&p[7]);
            it->fill = p[9];
            it->colour = getColour(&p[10]);
            return 14;
        case GFX_DL_LINE:
            it->x1 = get16(&p[5]);
            it->y1 = get16(&p[7]);
            it->colour = getColour(&p[9]);
            return 13;
        case GFX_DL_CIRCLE:
            it->h = (uint16_t)get16(&p[5]);
            it->colour = getColour(&p[7]);
            return 11;
        case GFX_DL_PIXELS:
            it->w = (uint16_t)get16(&p[5]);
            it->h = 1;
            it->fill = 1;
            it->colour = getColour(&p[7]);
            return 11;
        case GFX_DL_TEXT:
            it->font = p[1];
            it->align = p[2];
            it->x = get16(&p[3]);
            it->y = get16(&p[5]);
            it->w = (uint16_t)get16(&p[7]);
            it->clipTop = get16(&p[9]);
            it->clipBottom = get16(&p[11]);
            it->maxX = (uint16_t)get16(&p[13]);
            it->colour = getColour(&p[15]);
            it->n = p[19];
            it->chars = &p[20];
            return 20u + p[19];
        case GFX_DL_FULL_RECT:
            it->w = (uint16_t)get16(&p[5]);
            it->h = (uint16_t)get16(&p[7]);
            it->colour = getColour(&p[9]);
            return 13;
        case GFX_DL_FULL_TEXT:
            it->colour = getColour(&p[5]);
            it->font = p[9];
            it->n = p[10];
            it->chars = &p[11];
            return 11u + p[10];
        case GFX_DL_FULL_PAINT:
            it->x = get16(&p[1]);
            it->h = (uint16_t)get16(&p[5]);
            memcpy(&it->paint, &p[7], sizeof(it->paint));
            return 7u + sizeof(it->paint);
        default:
            return 0;
    }
}

/* First panel pixel of a UI pixel, and the one after its last. A single
 * pixel is always two wide, so that thin lines look the same everywhere. */
static inline int first(int v)
{
    return (v * 3) >> 1;
}

static inline int after(int v)
{
    return ((v + 1) * 3 + 1) >> 1;
}

static uint16_t to565(color_t c)
{
    return (uint16_t)(((c.r >> 3) << 11) | ((c.g >> 2) << 5) | (c.b >> 3));
}

static uint16_t blend(uint16_t old, uint16_t new, uint8_t alpha)
{
    uint32_t a = alpha, b = 255u - alpha;
    uint32_t r = (b * (old >> 11) + a * (new >> 11)) / 255;
    uint32_t g = (b * ((old >> 5) & 0x3f) + a * ((new >> 5) & 0x3f)) / 255;
    uint32_t l = (b * (old & 0x1f) + a * (new & 0x1f)) / 255;
    return (uint16_t)((r << 11) | (g << 5) | l);
}

/* Fill panel pixels x0 to x1 - 1 of rows y0 to y1 - 1, what is in the band */
static void fill(int x0, int y0, int x1, int y1, color_t c)
{
    if (x0 < 0)
        x0 = 0;
    if (x1 > W)
        x1 = W;
    if (y0 < bandTop)
        y0 = bandTop;
    if (y1 > bandEnd)
        y1 = bandEnd;
    uint16_t v = to565(c);
    for (int y = y0; y < y1; y++) {
        uint16_t *row = &band[(y - bandTop) * W];
        for (int x = x0; x < x1; x++)
            row[x] = (c.alpha == 255) ? v : blend(row[x], v, c.alpha);
    }
}

static void rect(const item_t *it)
{
    int x0 = first(it->x), x1 = after(it->x + it->w - 1);
    int y0 = first(it->y), y1 = after(it->y + it->h - 1);
    if (it->fill || it->w < 3 || it->h < 3) {
        fill(x0, y0, x1, y1, it->colour);
        return;
    }
    fill(x0, y0, x1, y0 + 2, it->colour);
    fill(x0, y1 - 2, x1, y1, it->colour);
    fill(x0, y0 + 2, x0 + 2, y1 - 2, it->colour);
    fill(x1 - 2, y0 + 2, x1, y1 - 2, it->colour);
}

static void line(const item_t *it)
{
    if (it->x == it->x1 || it->y == it->y1) {
        int x0 = it->x < it->x1 ? it->x : it->x1;
        int x1 = it->x < it->x1 ? it->x1 : it->x;
        int y0 = it->y < it->y1 ? it->y : it->y1;
        int y1 = it->y < it->y1 ? it->y1 : it->y;
        fill(first(x0), first(y0), after(x1), after(y1), it->colour);
        return;
    }
    int x = first(it->x), y = first(it->y);
    int x1 = first(it->x1), y1 = first(it->y1);
    int dx = abs(x1 - x), dy = -abs(y1 - y);
    int sx = x < x1 ? 1 : -1, sy = y < y1 ? 1 : -1;
    int err = dx + dy;
    /* Two pixels thick, across the way it runs */
    int tx = (dx >= -dy) ? 1 : 2, ty = (dx >= -dy) ? 2 : 1;
    for (;;) {
        fill(x, y, x + tx, y + ty, it->colour);
        if (x == x1 && y == y1)
            break;
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y += sy;
        }
    }
}

static int isqrt(int v)
{
    int r = 0;
    while ((r + 1) * (r + 1) <= v)
        r++;
    return r;
}

static void circle(const item_t *it)
{
    /* Row by row, between the outer and the inner edge */
    int cx = first(it->x) + 1, cy = first(it->y) + 1;
    int out = (it->h * 3 + 1) / 2, in = out - 2;
    int y0 = cy - out > bandTop ? cy - out : bandTop;
    int y1 = cy + out + 1 < bandEnd ? cy + out + 1 : bandEnd;
    for (int y = y0; y < y1; y++) {
        int d = y - cy;
        int a = isqrt(out * out + out - d * d);
        int b = (abs(d) <= in) ? isqrt(in * in + in - d * d) : -1;
        fill(cx - a, y, cx - b, y + 1, it->colour);
        fill(cx + b + 1, y, cx + a + 1, y + 1, it->colour);
        if (b < 0)
            fill(cx, y, cx + 1, y + 1, it->colour);
    }
}

/* A character, its baseline and left edge given, within some rows and up to
 * a column */
static void glyph(uint8_t font, uint8_t c, int x, int baseline, color_t colour,
                  int top, int bottom, int right)
{
    const GFXfont *f = scaledFonts[font];
    if (c < f->first || c > f->last)
        return;
    const GFXglyph *g = &f->glyph[c - f->first];
    const uint8_t *bits = &f->bitmap[g->bitmapOffset];
    x += g->xOffset;
    int y = baseline + g->yOffset;
    int r0 = y < bandTop ? bandTop - y : 0;
    int r1 = y + g->height > bandEnd ? bandEnd - y : g->height;
    for (int r = r0; r < r1; r++) {
        if (y + r < top || y + r >= bottom)
            continue;
        unsigned bit = (unsigned)r * g->width;
        for (int i = 0; i < g->width; i++, bit++) {
            if ((bits[bit >> 3] & (0x80 >> (bit & 7))) && x + i < right)
                fill(x + i, y + r, x + i + 1, y + r + 1, colour);
        }
    }
}

static int advanceOf(uint8_t font, uint8_t c)
{
    const GFXfont *f = scaledFonts[font];
    return (c < f->first || c > f->last) ? 0 : f->glyph[c - f->first].xAdvance;
}

static void fullText(const item_t *it)
{
    int x = it->x;
    if (it->y + 1 + scaledFonts[it->font]->yAdvance / 2 < bandTop
        || it->y - scaledFonts[it->font]->yAdvance > bandEnd)
        return;
    for (int i = 0; i < it->n; i++) {
        /* The glyphs hang from the row below the baseline */
        glyph(it->font, it->chars[i], x, it->y - 1, it->colour, 0, H, W);
        x += advanceOf(it->font, it->chars[i]);
    }
}

static void text(const item_t *it)
{
    if (it->font >= sizeof(scaledFonts) / sizeof(scaledFonts[0]) || it->n == 0)
        return;
    const GFXfont *f = scaledFonts[it->font];
    int baseline = (it->y * 3 + 1) / 2;
    if (baseline + f->yAdvance < bandTop || baseline - f->yAdvance > bandEnd)
        return;
    int top = first(it->clipTop), bottom = after(it->clipBottom);
    int right = after(it->maxX - 1);

    /* The width its layout gave it. Its own is not quite that: keep the edge
     * the text is aligned to, and close the letters up if it is too wide */
    int room = (it->w * 3 + 1) / 2, width = 0;
    for (int i = 0; i < it->n; i++)
        width += advanceOf(it->font, it->chars[i]);
    int excess = width > room ? width - room : 0;
    int x = first(it->x);
    if (it->align == TEXT_ALIGN_CENTER)
        x += (room - (width - excess)) / 2;
    else if (it->align == TEXT_ALIGN_RIGHT)
        x += room - (width - excess);

    int advance = 0;
    for (int i = 0; i < it->n; i++) {
        glyph(it->font, it->chars[i], x + advance - excess * i / it->n,
              baseline, it->colour, top, bottom, right);
        advance += advanceOf(it->font, it->chars[i]);
    }
}

static uint32_t hash(const uint16_t *p, size_t n)
{
    const uint32_t *w = (const uint32_t *)(const void *)p;
    uint32_t h = 0x811c9dc5;
    for (n /= 2; n > 0; n--) {
        h = (h ^ *w++) * 0x01000193;
        h ^= h >> 15;
    }
    return h != 0 ? h : 1;
}

void gfxScaled_render(const uint8_t *list, size_t len)
{
    gfxScaled_renderRows(list, len, 0, H);
}

void gfxScaled_renderRows(const uint8_t *list, size_t len, int top, int end)
{
    for (int b = top / GFX_BAND_ROWS; b < BANDS && b * GFX_BAND_ROWS < end;
         b++) {
        bandTop = (int16_t)(b * GFX_BAND_ROWS);
        bandEnd = (int16_t)(bandTop + GFX_BAND_ROWS);
        if (bandEnd > H)
            bandEnd = H;
        const uint16_t back = to565((color_t){ GFX_SCALED_BACK, GFX_SCALED_BACK,
                                               GFX_SCALED_BACK, 255 });
        for (size_t i = 0; i < sizeof(band) / sizeof(band[0]); i++)
            band[i] = back;

        item_t it;
        size_t n;
        for (size_t at = 0; (n = readItem(&list[at], len - at, &it)) != 0;
             at += n) {
            switch (it.type) {
                case GFX_DL_RECT:
                case GFX_DL_PIXELS:
                    rect(&it);
                    break;
                case GFX_DL_LINE:
                    line(&it);
                    break;
                case GFX_DL_FULL_RECT:
                    fill(it.x, it.y, it.x + it.w, it.y + it.h, it.colour);
                    break;
                case GFX_DL_FULL_TEXT:
                    fullText(&it);
                    break;
                case GFX_DL_FULL_PAINT:
                    if (it.y < bandEnd && it.y + it.h > bandTop) {
                        paintY = (int16_t)it.x;
                        it.paint();
                        paintY = 0;
                    }
                    break;
                case GFX_DL_CIRCLE:
                    circle(&it);
                    break;
                default:
                    text(&it);
                    break;
            }
        }

        uint32_t h = hash(band, sizeof(band) / sizeof(band[0]));
        if (h == sent[b])
            continue;
        display_sendBand((uint16_t)bandTop, (uint16_t)(bandEnd - bandTop),
                         band);
        sent[b] = h;
    }
}

void gfxScaled_invalidate(void)
{
    memset(sent, 0, sizeof(sent));
}

/* The UI pixels an item can touch */
static void bounds(const item_t *it, int *x0, int *y0, int *x1, int *y1)
{
    *x0 = it->x;
    *y0 = it->y;
    switch (it->type) {
        case GFX_DL_LINE:
            *x0 = it->x < it->x1 ? it->x : it->x1;
            *x1 = it->x < it->x1 ? it->x1 : it->x;
            *y0 = it->y < it->y1 ? it->y : it->y1;
            *y1 = it->y < it->y1 ? it->y1 : it->y;
            break;
        case GFX_DL_CIRCLE:
            *x0 = it->x - it->h;
            *x1 = it->x + it->h;
            *y0 = it->y - it->h;
            *y1 = it->y + it->h;
            break;
        case GFX_DL_TEXT: {
            /* Taller than any glyph, below the baseline too */
            int tall = scaledFonts[it->font]->yAdvance * 2 / 3 + 1;
            *x1 = it->x + it->w;
            *y0 = it->y - tall;
            *y1 = it->y + tall / 2;
            if (*y0 < it->clipTop)
                *y0 = it->clipTop;
            if (*y1 > it->clipBottom)
                *y1 = it->clipBottom;
            break;
        }
        case GFX_DL_FULL_RECT:
        case GFX_DL_FULL_TEXT:
        case GFX_DL_FULL_PAINT:
            /* Never under a rectangle: such a screen is drawn on its own */
            *x0 = *y0 = INT16_MIN;
            *x1 = *y1 = INT16_MAX;
            break;
        default:
            *x1 = it->x + it->w - 1;
            *y1 = it->y + it->h - 1;
            break;
    }
}

size_t gfxScaled_compact(uint8_t *list, size_t len)
{
    size_t out = 0;
    item_t it, over;
    size_t n, m;
    for (size_t at = 0; (n = readItem(&list[at], len - at, &it)) != 0;
         at += n) {
        int x0, y0, x1, y1;
        bool hidden = false;
        bounds(&it, &x0, &y0, &x1, &y1);
        for (size_t next = at + n;
             !hidden && (m = readItem(&list[next], len - next, &over)) != 0;
             next += m) {
            hidden = over.type == GFX_DL_RECT && over.fill
                  && over.colour.alpha == 255 && over.x <= x0 && over.y <= y0
                  && over.x + over.w > x1 && over.y + over.h > y1;
        }
        if (!hidden) {
            memmove(&list[out], &list[at], n);
            out += n;
        }
    }
    return out;
}

static uint8_t *put16(uint8_t *p, int v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    return p + 2;
}

static uint8_t *putColour(uint8_t *p, color_t c)
{
    p[0] = c.r;
    p[1] = c.g;
    p[2] = c.b;
    p[3] = c.alpha;
    return p + 4;
}

void gfxFull_rect(int x, int y, int w, int h, color_t colour)
{
    if (w <= 0 || h <= 0)
        return;
    uint8_t *p = gfxScaled_item(GFX_DL_FULL_RECT, 12);
    if (p == NULL)
        return;
    putColour(put16(put16(put16(put16(p, x), y + shiftY), w), h), colour);
}

int gfxFull_width(enum fullFont font, const char *text)
{
    int w = 0;
    for (; *text != '\0'; text++)
        w += advanceOf((uint8_t)font, (uint8_t)*text);
    return w;
}

int gfxFull_capHeight(enum fullFont font)
{
    const GFXfont *f = scaledFonts[font];
    return f->glyph['0' - f->first].height;
}

void gfxFull_text(int x, int y, enum fullFont font, textAlign_t align,
                  color_t colour, const char *text)
{
    size_t n = strlen(text);
    if (n == 0)
        return;
    if (n > 60)
        n = 60;
    if (align != TEXT_ALIGN_LEFT) {
        int w = gfxFull_width(font, text);
        x -= (align == TEXT_ALIGN_CENTER) ? w / 2 : w;
    }
    uint8_t *p = gfxScaled_item(GFX_DL_FULL_TEXT, 10 + n);
    if (p == NULL)
        return;
    p = putColour(put16(put16(p, x), y + shiftY), colour);
    p[0] = (uint8_t)font;
    p[1] = (uint8_t)n;
    memcpy(&p[2], text, n);
}

void gfxFull_paint(int y, int h, void (*paint)(void))
{
    uint8_t *p = gfxScaled_item(GFX_DL_FULL_PAINT, 6 + sizeof(paint));
    if (p == NULL)
        return;
    memcpy(put16(put16(put16(p, shiftY), y + shiftY), h), &paint,
           sizeof(paint));
}

void gfxFull_shift(int dy)
{
    shiftY = (int16_t)dy;
}

int gfxFull_shifted(void)
{
    return shiftY;
}

int gfxFull_bandTop(void)
{
    return bandTop - paintY;
}

void gfxFull_fill(int x, int y, int w, int h, color_t colour)
{
    fill(x, y + paintY, x + w, y + h + paintY, colour);
}

void gfxFull_pixels(int x, int y, int w, const uint16_t *pixels)
{
    y += paintY;
    if (y >= bandTop && y < bandEnd && x >= 0 && x + w <= W)
        memcpy(&band[(y - bandTop) * W + x], pixels, (size_t)w * 2);
}
