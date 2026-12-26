/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/AFSK/Afsk.h"
#include <math.h>
#include <string.h>

static void toneInit(struct afskTone *t, float hz)
{
    const float turn = 2.0f * 3.14159265f * hz / AFSK_RATE;
    memset(t, 0, sizeof(*t));
    t->c = 1.0f;
    t->dc = cosf(turn);
    t->ds = sinf(turn);
}

static float toneSample(struct afskTone *t, uint8_t at, float x)
{
    const float c = t->c * t->dc - t->s * t->ds;
    const float s = t->c * t->ds + t->s * t->dc;
    /* Kept at length 1 */
    const float k = 1.5f - 0.5f * (c * c + s * s);
    t->c = c * k;
    t->s = s * k;

    t->sumI += x * t->c - t->i[at];
    t->sumQ += x * t->s - t->q[at];
    t->i[at] = x * t->c;
    t->q[at] = x * t->s;
    return sqrtf(t->sumI * t->sumI + t->sumQ * t->sumQ);
}

/** The sums anew, once a window: rounding would add up in them */
static void toneSum(struct afskTone *t, uint8_t window)
{
    t->sumI = 0.0f;
    t->sumQ = 0.0f;
    for (uint8_t i = 0; i < window; i++) {
        t->sumI += t->i[i];
        t->sumQ += t->q[i];
    }
}

void afsk_init(struct afsk *a, float markHz, float spaceHz, uint8_t window)
{
    toneInit(&a->mark, markHz);
    toneInit(&a->space, spaceHz);
    a->window = window;
    a->at = 0;
}

void afsk_sample(struct afsk *a, float sample, float *mark, float *space)
{
    *mark = toneSample(&a->mark, a->at, sample);
    *space = toneSample(&a->space, a->at, sample);
    if (++a->at == a->window) {
        a->at = 0;
        toneSum(&a->mark, a->window);
        toneSum(&a->space, a->window);
    }
}

void afskClock_init(struct afskClock *c, float baud)
{
    c->phase = 0;
    c->step = (uint32_t)(baud / AFSK_RATE * 4294967296.0f);
    c->level = 0;
}

int afskClock_sample(struct afskClock *c, uint8_t level)
{
    const int32_t before = c->phase;
    c->phase = (int32_t)((uint32_t)c->phase + c->step);
    const int bit = (before > 0 && c->phase < 0) ? level : -1;
    if (level != c->level) {
        c->level = level;
        c->phase -= c->phase / 4;
    }
    return bit;
}
