/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/pictures.h"
#include "hwconfig.h"

#ifdef CONFIG_SAVED_PICTURES
#include <string.h>
#include "core/crc.h"

#define MAGIC 0x31434950u /* "PIC1" */
#define HEAD 256u         /* A page: the rows come after it */
#define ROW_BYTES (SSTV_WIDTH / 4 * 5)

struct head {
    uint32_t magic;
    uint32_t seq; /* The newest has the highest */
    struct pictureInfo info;
    uint16_t crc; /* Of all before it */
};
_Static_assert(HEAD + SSTV_ROWS * ROW_BYTES <= PICTURE_SLOT, "slot too small");

static bool headRead(unsigned slot, struct head *h)
{
    return pictureStore_read(slot * PICTURE_SLOT, h, sizeof(*h))
        && h->magic == MAGIC
        && h->crc == crc_ccitt(h, offsetof(struct head, crc))
        && h->info.rows <= SSTV_ROWS;
}

/** The n-th newest. @return its slot, -1 if there is none */
static int find(unsigned n, struct head *h)
{
    uint32_t below = UINT32_MAX;
    for (;;) {
        uint32_t best = 0;
        int at = -1;
        for (int i = 0; i < PICTURES_MAX; i++)
            if (headRead(i, h) && h->seq < below && h->seq > best) {
                best = h->seq;
                at = i;
            }
        if (at < 0 || n-- == 0) {
            if (at >= 0)
                headRead(at, h);
            return at;
        }
        below = best;
    }
}

uint8_t pictures_count(void)
{
    struct head h;
    uint8_t n = 0;
    for (unsigned i = 0; i < PICTURES_MAX; i++)
        n += headRead(i, &h);
    return n;
}

bool pictures_info(uint8_t n, struct pictureInfo *out)
{
    struct head h;
    const int at = find(n, &h);
    if (at < 0)
        return false;
    *out = h.info;
    out->mode[sizeof(out->mode) - 1] = '\0';
    out->slot = (uint8_t)at;
    return true;
}

static int limit(int v)
{
    return v < 0 ? 0 : v > 63 ? 63 : v;
}

/* Four pixels in five bytes: the greens, then red and blue less green */
static void encode(const uint16_t *p, uint8_t *to)
{
    uint32_t greens = 0;
    int red = 2, blue = 2; /* To round the mean */
    for (int k = 0; k < 4; k++) {
        const int g = (p[k] >> 5) & 63;
        greens = greens << 6 | g;
        red += ((p[k] >> 11) << 1) - g;
        blue += ((p[k] & 31) << 1) - g;
    }
    to[0] = (uint8_t)(greens >> 16);
    to[1] = (uint8_t)(greens >> 8);
    to[2] = (uint8_t)greens;
    to[3] = (uint8_t)(red >> 2);
    to[4] = (uint8_t)(blue >> 2);
}

bool pictures_row(uint8_t slot, unsigned y, uint16_t rgb[SSTV_WIDTH])
{
    uint8_t row[ROW_BYTES];
    if (slot >= PICTURES_MAX || y >= SSTV_ROWS
        || !pictureStore_read(slot * PICTURE_SLOT + HEAD + y * ROW_BYTES, row,
                              sizeof(row)))
        return false;
    const uint8_t *from = row;
    for (unsigned x = 0; x < SSTV_WIDTH; x += 4, from += 5) {
        uint32_t greens = (uint32_t)from[0] << 16 | from[1] << 8 | from[2];
        for (int k = 3; k >= 0; k--, greens >>= 6) {
            const int g = greens & 63;
            rgb[x + k] = (uint16_t)((limit(g + (int8_t)from[3]) >> 1) << 11
                                    | g << 5
                                    | limit(g + (int8_t)from[4]) >> 1);
        }
    }
    return true;
}

bool pictures_delete(uint8_t slot)
{
    /* The magic cleared: no erase needed, and gone at once */
    const uint32_t gone = 0;
    return slot < PICTURES_MAX
        && pictureStore_write(slot * PICTURE_SLOT, &gone, sizeof(gone));
}

enum pictureSave pictures_save(const struct sstv *s, const datetime_t *when)
{
    struct head h;
    uint8_t row[ROW_BYTES];

    if (s == NULL || s->name == NULL || s->row == 0
        || s->state == SSTV_RECEIVING)
        return PICTURE_FAILED;

    /* The next free slot after the newest, so that the wear goes round */
    const int newest = find(0, &h);
    const uint32_t seq = (newest < 0) ? 1 : h.seq + 1;
    int slot = -1;
    for (int i = 1; i <= PICTURES_MAX && slot < 0; i++)
        if (!headRead((newest + i) % PICTURES_MAX, &h))
            slot = (newest + i) % PICTURES_MAX;
    if (slot < 0)
        return PICTURE_FULL;

    memset(&h, 0, sizeof(h));
    h.magic = MAGIC;
    h.seq = seq;
    h.info.when = *when;
    h.info.rows = s->rows;
    h.info.broken = s->broken;
    strncpy(h.info.mode, s->name, sizeof(h.info.mode) - 1);
    h.crc = crc_ccitt(&h, offsetof(struct head, crc));

    if (!pictureStore_erase(slot))
        return PICTURE_FAILED;
    for (unsigned y = 0; y < h.info.rows; y++) {
        for (unsigned x = 0; x < SSTV_WIDTH; x += 4)
            encode(&s->picture[y * SSTV_WIDTH + x], &row[x / 4 * 5]);
        if (!pictureStore_write(slot * PICTURE_SLOT + HEAD + y * ROW_BYTES,
                                row, sizeof(row)))
            return PICTURE_FAILED;
    }
    /* Another picture has begun over it meanwhile: not this one */
    if (s->state == SSTV_RECEIVING
        || !pictureStore_write(slot * PICTURE_SLOT, &h, sizeof(h))
        || !headRead(slot, &h))
        return PICTURE_FAILED;
    return PICTURE_SAVED;
}
#endif
