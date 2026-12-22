/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/vsc.h"
#include <string.h>

/* A block has a level when its mean |sample| reaches this (16 bit samples) */
#define MIN_LEVEL 120
/* Blocks of the window that must have a level */
#define MIN_ACTIVE 4
/* Mean change of level from block to block, over the level, per cent */
#define MIN_MODULATION 22
/* Zero crossings per sample of the blocks with a level, per mille: speech
 * 20 to 300, a tone of 1 kHz 250, noise 400 and up, a tone of 2 kHz 500 */
#define MIN_CROSS 20
#define MAX_CROSS 300
/* A sample this close to zero does not count as a zero crossing */
#define DEADBAND 24

void vsc_init(struct vsc *v)
{
    memset(v, 0, sizeof(*v));
}

/** Judge the window, after a block */
static bool judge(const struct vsc *v)
{
    if (v->blocks < VSC_WINDOW)
        return false;

    uint32_t sum = 0, change = 0, cross = 0;
    unsigned active = 0;
    for (unsigned i = 0; i < VSC_WINDOW; i++) {
        /* In time order: the oldest is the one at pos */
        unsigned a = (v->pos + i) % VSC_WINDOW;
        unsigned b = (v->pos + i + 1) % VSC_WINDOW;
        sum += v->level[a];
        if (i + 1 < VSC_WINDOW)
            change += (v->level[a] > v->level[b]) ? v->level[a] - v->level[b]
                                                  : v->level[b] - v->level[a];
        if (v->level[a] >= MIN_LEVEL) {
            active++;
            cross += v->cross[a];
        }
    }
    if (active < MIN_ACTIVE)
        return false;
    /* Crossings per sample, per mille, of the blocks with a level */
    uint32_t rate = cross * 1000u / (active * VSC_BLOCK);
    if (rate < MIN_CROSS || rate > MAX_CROSS)
        return false;
    /* 7 changes between 8 blocks: scale to the sum of 8 levels */
    return change * 8u * 100u >= sum * 7u * MIN_MODULATION;
}

static void endBlock(struct vsc *v)
{
    v->level[v->pos] = (uint16_t)(v->sum / VSC_BLOCK);
    v->cross[v->pos] = v->crossings;
    v->pos = (uint8_t)((v->pos + 1) % VSC_WINDOW);
    if (v->blocks < VSC_WINDOW)
        v->blocks++;
    v->sum = 0;
    v->crossings = 0;
    v->fill = 0;

    if (judge(v)) {
        v->open = true;
        v->hang = VSC_HANG_BLOCKS;
    } else if (v->hang > 0) {
        if (--v->hang == 0)
            v->open = false;
    } else {
        v->open = false;
    }
}

bool vsc_feed(struct vsc *v, const int16_t *samples, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        /* Take out the DC level: a one pole filter, about 6 Hz */
        v->dc += ((int32_t)samples[i] * 64 - v->dc) / 64;
        int32_t x = samples[i] - v->dc / 64;
        if (x > 32767)
            x = 32767;
        if (x < -32768)
            x = -32768;

        v->sum += (uint32_t)(x < 0 ? -x : x);
        if ((x > DEADBAND && v->prev < -DEADBAND)
            || (x < -DEADBAND && v->prev > DEADBAND))
            v->crossings++;
        if (x > DEADBAND || x < -DEADBAND)
            v->prev = (int16_t)x;

        if (++v->fill == VSC_BLOCK)
            endBlock(v);
    }
    return v->open;
}
