/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/SSTV/Sstv.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

#define PI 3.14159265f
#define MS (SSTV_RATE / 1000) /* Samples */

#define CENTRE 1900.0f
#define BLACK 1500.0f
#define WHITE 2300.0f
#define SYNC_BELOW 1350.0f
#define SMOOTH_LATE 0.6f /* ms, by looking for them in s->slow */

/* The header: 300 ms of 1900 Hz, a start bit, 7 bits, parity and a stop bit */
#define LEAD (150 * MS)
#define BIT (30 * MS)
#define EDGE 1550.0f
/* The start bit is seen this much late, and the filter's delay */
#define SEEN_LATE 3.2f

#define SYNC_AROUND 6.0f /* ms a sync pulse is looked for before and after */
#define MISSED 12        /* Pulses, until the signal is given up */

/* What a segment of a group of lines is: a colour, or brightness and the two
 * colour differences. LUMA2 is the group's second line. */
enum { RED, GREEN, BLUE, UNUSED };
enum { LUMA, DIFF_RED, DIFF_BLUE, LUMA2 };

/* Times in ms. The groups begin with their sync pulse, Scottie's after it */
struct sstvMode {
    uint8_t code;
    char name[12];
    uint16_t lines;
    uint8_t rows;    /* On the screen */
    uint8_t inGroup; /* Lines */
    bool diffs;
    float first;     /* From the header's end to the first group */
    float length;
    float sync, syncLength;
    struct {
        uint8_t what;
        float start, length;
    } segments[4];
};

#define MARTIN(code, name, lines, colour)                                 \
    {                                                                     \
        code, name, lines, 192 * lines / 256, 1, false, 0,                \
            4.862f + 4 * 0.572f + 3 * colour, 0, 4.862f,                  \
        {                                                                 \
            { GREEN, 5.434f, colour }, { BLUE, 6.006f + colour, colour }, \
            {                                                             \
                RED, 6.578f + 2 * colour, colour                          \
            }                                                             \
        }                                                                 \
    }
#define SCOTTIE(code, name, colour)                                            \
    {                                                                          \
        code, name, 256, 192, 1, false, 9, 13.5f + 3 * colour, 3 + 2 * colour, \
            9,                                                                 \
        {                                                                      \
            { GREEN, 1.5f, colour }, { BLUE, 3 + colour, colour },             \
            {                                                                  \
                RED, 13.5f + 2 * colour, colour                                \
            }                                                                  \
        }                                                                      \
    }
#define PD(code, name, lines, rows, part)                              \
    {                                                                  \
        code, name, lines, rows, 2, true, 0, 22.08f + 4 * part, 0, 20, \
        {                                                              \
            { LUMA, 22.08f, part }, { DIFF_RED, 22.08f + part, part }, \
                { DIFF_BLUE, 22.08f + 2 * part, part },                \
            {                                                          \
                LUMA2, 22.08f + 3 * part, part                         \
            }                                                          \
        }                                                              \
    }

static const struct sstvMode modes[] = {
    MARTIN(44, "Martin 1", 256, 146.432f),
    MARTIN(40, "Martin 2", 256, 73.216f),
    SCOTTIE(60, "Scottie 1", 138.240f),
    SCOTTIE(56, "Scottie 2", 88.064f),
    SCOTTIE(76, "Scottie DX", 345.6f),
    { 8,
      "Robot 36",
      240,
      180,
      2,
      true,
      0,
      300,
      0,
      9,
      { { LUMA, 12, 88 },
        { DIFF_RED, 106, 44 },
        { LUMA2, 162, 88 },
        { DIFF_BLUE, 256, 44 } } },
    { 12,
      "Robot 72",
      240,
      180,
      1,
      true,
      0,
      300,
      0,
      9,
      { { LUMA, 12, 138 }, { DIFF_RED, 156, 69 }, { DIFF_BLUE, 231, 69 } } },
    PD(93, "PD 50", 256, 192, 91.52f),
    PD(99, "PD 90", 256, 192, 170.24f),
    PD(95, "PD 120", 496, 186, 121.6f),
    PD(98, "PD 160", 400, 187, 195.584f),
    PD(96, "PD 180", 496, 186, 183.04f),
    PD(97, "PD 240", 496, 186, 244.48f),
    PD(94, "PD 290", 616, 185, 228.8f),
};

void sstv_init(struct sstv *s, uint16_t *picture)
{
    memset(s, 0, sizeof(*s));
    s->picture = picture;
    for (int i = 0; i < SSTV_CARRIER; i++) {
        const float a = 2 * PI * CENTRE / SSTV_RATE * (float)i;
        s->cosine[i] = cosf(a);
        s->sine[i] = -sinf(a);
    }
    /* A low-pass at 1.1 kHz: the tones, and the changes between them */
    float sum = 0;
    for (int i = 0; i < SSTV_TAPS; i++) {
        const float x = (float)(i - SSTV_TAPS / 2);
        const float w = 2 * PI * 1100 / SSTV_RATE;
        s->taps[i] = (x == 0 ? w : sinf(w * x) / x)
                   * (0.54f + 0.46f * cosf(PI * x / (SSTV_TAPS / 2 + 1)));
        sum += s->taps[i];
    }
    for (int i = 0; i < SSTV_TAPS; i++)
        s->taps[i] /= sum;
    s->slow = CENTRE;
}

/** @return the frequency of the tone in it, in Hz */
static float tone(struct sstv *s, float x)
{
    s->i[s->at] = x * s->cosine[s->turn];
    s->q[s->at] = x * s->sine[s->turn];
    if (++s->turn == SSTV_CARRIER)
        s->turn = 0;
    if (++s->at == SSTV_TAPS)
        s->at = 0;
    float i = 0, q = 0;
    for (int k = 0; k < SSTV_TAPS; k++) {
        const int n = (s->at + k) % SSTV_TAPS;
        i += s->taps[k] * s->i[n];
        q += s->taps[k] * s->q[n];
    }
    const float re = i * s->lastI + q * s->lastQ;
    const float im = q * s->lastI - i * s->lastQ;
    s->lastI = i;
    s->lastQ = q;
    if (re == 0 && im == 0)
        return 0;
    return CENTRE + atan2f(im, re) * (SSTV_RATE / (2 * PI));
}

static bool begin(struct sstv *s, uint8_t code)
{
    const struct sstvMode *m = NULL;
    for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); i++)
        if (modes[i].code == code)
            m = &modes[i];
    s->state = SSTV_WAITING;
    if (m == NULL)
        return false;

    s->mode = m;
    memset(s->picture, 0, SSTV_WIDTH * SSTV_ROWS * sizeof(uint16_t));
    memset(s->line, 0, sizeof(s->line));
    memset(s->mix, 0, sizeof(s->mix));
    s->mixed = 0;
    s->mixRow = 0;
    s->t = SEEN_LATE - m->first;
    s->step = 1000.0f / SSTV_RATE;
    s->late = 0;
    s->syncSum = 0;
    s->syncs = 0;
    s->missed = 0;
    s->group = 0;
    /* The first one of those that begin with it is partly over */
    s->looked = m->sync == 0;
    s->segment = -1;
    s->row = 0;
    s->rows = m->rows;
    s->broken = false;
    s->name = m->name;
    s->state = SSTV_RECEIVING;
    return true;
}

/** Look for a picture's header. @return true at its end. */
static bool header(struct sstv *s, float hz)
{
    s->slow += (hz - s->slow) * 0.03f;
    if (s->state == SSTV_WAITING) {
        if (s->slow > CENTRE - 100 && s->slow < CENTRE + 100) {
            if (s->lead < LEAD)
                s->lead++;
        } else if (s->slow < EDGE) {
            if (s->lead >= LEAD) {
                s->state = SSTV_HEADER;
                s->since = 0;
                s->bits = 0;
                s->sum = 0;
                s->count = 0;
            }
            s->lead = 0;
        } else if (s->slow > CENTRE + 200 && s->lead > 0) {
            s->lead--;
        }
        return false;
    }

    const uint16_t bit = s->since / BIT, in = s->since % BIT;
    s->since++;
    if (in >= BIT / 4 && in < BIT * 3 / 4) {
        s->sum += hz;
        s->count++;
    } else if (in == BIT * 3 / 4) {
        const float f = s->sum / s->count;
        s->sum = 0;
        s->count = 0;
        const bool ends = bit == 0 || bit == 9;
        if (ends ? (f < 1130 || f > 1270) : (f < 1000 || f > 1400)) {
            s->state = SSTV_WAITING;
            /* The short pulse in the middle of the tone was no start */
            return false;
        }
        if (!ends && f < 1200)
            s->bits |= (uint16_t)(1u << (bit - 1));
    }
    if (s->since < 10 * BIT)
        return false;
    if (__builtin_popcount(s->bits) & 1) {
        s->state = SSTV_WAITING;
        return false;
    }
    return begin(s, s->bits & 0x7F);
}

static uint8_t clip(int v)
{
    return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
}

static void flushRow(struct sstv *s)
{
    if (s->mixed == 0 || s->mixRow >= SSTV_ROWS)
        return;
    uint16_t *to = &s->picture[s->mixRow * SSTV_WIDTH];
    for (int x = 0; x < SSTV_WIDTH; x++) {
        const unsigned r = s->mix[x][0] / s->mixed, g = s->mix[x][1] / s->mixed,
                       b = s->mix[x][2] / s->mixed;
        to[x] = (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3);
    }
    memset(s->mix, 0, sizeof(s->mix));
    s->mixed = 0;
    s->row = (uint8_t)(s->mixRow + 1);
}

/** A line is complete: into the row of the screen it belongs to */
static void putLine(struct sstv *s, unsigned number, bool second)
{
    const struct sstvMode *m = s->mode;
    const uint8_t row = (uint8_t)(number * m->rows / m->lines);
    if (row != s->mixRow) {
        flushRow(s);
        s->mixRow = row;
    }
    s->mixed++;
    /* The outermost ones are half of the pulses beside them */
    for (int i = 0; i < 4; i++) {
        uint8_t *const line = s->line[i];
        line[0] = line[1] = line[2];
        line[SSTV_WIDTH - 1] = line[SSTV_WIDTH - 2] = line[SSTV_WIDTH - 3];
    }
    for (int x = 0; x < SSTV_WIDTH; x++) {
        int r = s->line[RED][x], g = s->line[GREEN][x], b = s->line[BLUE][x];
        if (m->diffs) {
            const int y = s->line[second ? LUMA2 : LUMA][x];
            const int dr = s->line[DIFF_RED][x] - 128;
            const int db = s->line[DIFF_BLUE][x] - 128;
            r = clip(y + dr * 359 / 256);
            g = clip(y - (dr * 183 + db * 88) / 256);
            b = clip(y + db * 454 / 256);
        }
        s->mix[x][0] += (uint16_t)r;
        s->mix[x][1] += (uint16_t)g;
        s->mix[x][2] += (uint16_t)b;
    }
}

static void putPixel(struct sstv *s)
{
    if (s->segment >= 0 && s->levels > 0)
        s->line[s->mode->segments[s->segment].what][s->pixel] = clip(
            (int)((s->level / s->levels - BLACK) * (255 / (WHITE - BLACK))));
    s->level = 0;
    s->levels = 0;
}

static void lookAtSync(struct sstv *s, float hz)
{
    const struct sstvMode *m = s->mode;
    /* One at the beginning is looked for from the end of the group before */
    float t = s->t - m->sync - SMOOTH_LATE;
    if (t > m->length / 2)
        t -= m->length;
    if (t < -SYNC_AROUND)
        return;
    if (t < m->syncLength + SYNC_AROUND) {
        if (!s->looked && hz < SYNC_BELOW) {
            s->syncSum += t;
            s->syncs++;
        }
        return;
    }
    if (s->looked)
        return;
    s->looked = true;
    const float length = s->syncs * s->step;
    if (length > m->syncLength * 0.6f && length < m->syncLength * 1.5f) {
        s->late = s->syncSum / s->syncs - m->syncLength / 2;
        s->missed = 0;
    } else {
        s->missed++;
    }
    s->syncSum = 0;
    s->syncs = 0;
}

static bool receive(struct sstv *s, float hz)
{
    const struct sstvMode *m = s->mode;
    bool news = false;

    s->slow += (hz - s->slow) * 0.12f;
    lookAtSync(s, s->slow);
    int segment = -1, pixel = 0;
    for (int i = 0; i < 4; i++) {
        const float in = s->t - m->segments[i].start;
        if (in >= 0 && in < m->segments[i].length) {
            segment = i;
            pixel = (int)(in * SSTV_WIDTH / m->segments[i].length);
        }
    }
    if (segment != s->segment || pixel != s->pixel) {
        putPixel(s);
        s->segment = (int16_t)segment;
        s->pixel = (int16_t)(pixel < SSTV_WIDTH ? pixel : SSTV_WIDTH - 1);
    }
    /* The jump into or out of white and black goes beyond them */
    s->level += hz < 1100 ? 1100 : hz > 2700 ? 2700 : hz;
    s->levels++;

    s->t += s->step;
    if (s->t >= m->length) {
        putPixel(s);
        s->segment = -1;
        for (unsigned i = 0; i < m->inGroup; i++)
            putLine(s, s->group * m->inGroup + i, i != 0);
        s->group++;
        s->t -= m->length;
        s->looked = false;
        /* Quickly at first, then little by little; the clock along with it */
        s->t -= s->late * (s->group < 6 ? 0.6f : 0.25f);
        if (s->group > 2)
            s->step *= 1 - s->late * 0.04f / m->length;
        s->late = 0;
        news = true;
    }
    const bool over = s->group * m->inGroup >= m->lines;
    if (over || s->missed >= MISSED) {
        flushRow(s);
        s->broken = !over;
        s->state = SSTV_WAITING;
        s->lead = 0;
        s->slow = CENTRE;
        news = true;
    }
    return news;
}

bool sstv_sample(struct sstv *s, float sample)
{
    const float hz = tone(s, sample);
    if (s->state == SSTV_RECEIVING)
        return receive(s, hz);
    return header(s, hz);
}
