/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/Morse/Morse.h"
#include <string.h>

/* 2 cos(2 pi f / 6000) in 1/16384, f from 400 to 1200 Hz */
static const int16_t coeff[MORSE_BINS] = {
    29935, 29197, 28378, 27482, 26510, 25466, 24351, 23170,
    21926, 20622, 19261, 17847, 16384, 14876, 13328, 11743,
    10126,
};
#define COEFF(k) ((float)coeff[k] * (1.0f / 16384))

/* The part of a frame's energy that one tone must have to stand out, to be
 * followed, and to be a mark once it is */
#define PURE_START 0.55f
#define PURE_MARK 0.30f
/* Amplitude of a tone, in sample units, below which it is nothing */
#define AMP_MIN 100.0f
#define START_FRAMES 3
#define GAP_END 150 /* Frames of silence that end it: 1.5 s */
#define UNIT_MIN 3  /* A dot, frames: 40 words a minute */
#define UNIT_MAX 14 /* 8.5 words a minute */

enum {
    FOLLOWING = 1,
    MARK = 2,
    TURNING = 4, /* One frame said otherwise */
    CUT = 8,     /* The first word kept has lost its start */
};

/* A code is a 1, then 0 for a dot and 1 for a dash */
static const char letters[65] =
    "\?\?ETIANMSURWDKGOHVF\?L\?PJBXCYZQ\?\?"
    "54\?3\?\?\?2\?\?\?\?\?\?\?16\?/\?\?\?\?\?7\?\?\?8\?90";

void morse_init(struct morse *m)
{
    memset(m, 0, sizeof(*m));
}

static bool isLetter(char c)
{
    return c >= 'A' && c <= 'Z';
}

static bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}

/**
 * Shaped like a call sign: a prefix of one or two with a letter, a digit and
 * one to three letters (VE3ABC), or two to four letters and two to four
 * digits (WQAB123); /R and such after it.
 */
static bool callSign(const char *w)
{
    const char *end = strchr(w, '/');
    const size_t n = end != NULL ? (size_t)(end - w) : strlen(w);
    if (n < 4)
        return false;

    size_t tail = 0;
    while (tail < n && isLetter(w[n - 1 - tail]))
        tail++;
    if (tail >= 1 && tail <= 3 && n - tail >= 2 && n - tail <= 3) {
        const size_t digit = n - tail - 1;
        if (isDigit(w[digit])
            && (isLetter(w[0]) || (digit == 2 && isLetter(w[1]))))
            return true;
    }

    size_t head = 0;
    while (head < n && isLetter(w[head]))
        head++;
    size_t i = head;
    while (i < n && isDigit(w[i]))
        i++;
    return head >= 2 && head <= 4 && i == n && n - head >= 2 && n - head <= 4;
}

/** A word that was read: a call sign, or the same three or more twice */
static bool word(struct morse *m, const char *w, char *id)
{
    size_t n = strlen(w), weak = 0;
    /* What noise and speech are read as */
    for (size_t i = 0; i < n; i++)
        weak += w[i] == 'E' || w[i] == 'T' || w[i] == 'I';
    if (n < 3 || weak * 2 >= n)
        return false;
    const bool again = strcmp(w, m->last) == 0;
    strcpy(m->last, w);
    if (!again && !callSign(w))
        return false;
    strcpy(id, w);
    return true;
}

/** Read the first `count` runs. @return true with a call sign */
static bool read(struct morse *m, unsigned count, char *id)
{
    const uint8_t *r = m->runs;
    if (count < 11) /* Six marks: less is not a call sign */
        return false;
    /* Two lengths of marks: dots and dashes */
    unsigned lo = 255, hi = 0;
    for (unsigned i = 0; i < count; i += 2) {
        lo = r[i] < lo ? r[i] : lo;
        hi = r[i] > hi ? r[i] : hi;
    }
    float a = 0, b = 0;
    unsigned na = 0, nb = 0;
    for (unsigned i = 0; i < count; i += 2) {
        if (2u * r[i] < lo + hi) {
            a += r[i];
            na++;
        } else {
            b += r[i];
            nb++;
        }
    }
    if (na == 0 || nb == 0)
        return false;
    const float dot = a / na, dash = b / nb;
    const unsigned marks = na + nb;
    if (dash < 2.0f * dot || dash > 4.6f * dot)
        return false;
    /* A tone may fade in and out: by the two together */
    const float unit = (dot + dash / 3.0f) * 0.5f;
    if (unit < UNIT_MIN - 0.3f || unit > UNIT_MAX)
        return false;

    /* Morse is regular, speech and noise are not */
    unsigned bad = 0;
    for (unsigned i = 0; i < count; i++) {
        const float len = r[i];
        if (i % 2 == 0) {
            const float want = (2.0f * len < dot + dash) ? dot : dash;
            bad += len < 0.6f * want - 0.5f || len > 1.4f * want + 0.5f;
        } else if (len < 2.0f * unit) {
            bad += len < 0.5f * unit - 0.5f || len > 1.6f * unit + 0.5f;
        }
    }
    if (bad > marks / 12)
        return false;

    char w[MORSE_ID_MAX];
    size_t n = 0;
    unsigned code = 1;
    /* Its start was left behind */
    bool spoilt = (m->flags & CUT) != 0;
    for (unsigned i = 0; i < count; i += 2) {
        code = code << 1 | (2.0f * r[i] >= dot + dash);
        if (code > 63)
            code = 64; /* Too long to be anything */
        /* At the end, the silence that was waited for, if any: a word the
         * audio stops in may be only a part of one */
        const float space = (i + 1 <= m->count) ? r[i + 1] : 0.0f;
        if (space < 2.0f * unit)
            continue;
        const char c = code < 64 ? letters[code] : '?';
        code = 1;
        spoilt = spoilt || c == '?' || n + 1 >= sizeof(w);
        if (!spoilt)
            w[n++] = c;
        if (space < 5.0f * unit)
            continue;
        w[n] = '\0';
        if (!spoilt && word(m, w, id))
            return true;
        n = 0;
        spoilt = false;
    }
    return false;
}

/** The end of a transmission: read it and listen for the next */
static bool finish(struct morse *m, unsigned count, char *id)
{
    const bool got = read(m, count, id);
    m->flags = 0;
    m->streak = 0;
    return got;
}

/** A frame is there: mark or space, and what follows from it */
static bool frame(struct morse *m, char *id)
{
    float power[MORSE_BINS];
    unsigned best = 0;
    for (unsigned k = 0; k < MORSE_BINS; k++) {
        const float a = m->s1[k], b = m->s2[k];
        power[k] = a * a + b * b - COEFF(k) * a * b;
        m->s1[k] = m->s2[k] = 0;
        if (power[k] > power[best])
            best = k;
    }
    /* A pure tone of amplitude A: power (A N / 2)^2, energy A^2 N / 2 */
    const float energy = m->energy * (MORSE_FRAME / 2);
    m->energy = 0;
    const float min = AMP_MIN * MORSE_FRAME / 2;
    const bool stands = power[best] > PURE_START * energy
                     && power[best] > min * min;

    if (!(m->flags & FOLLOWING)) {
        const bool same = best + 1 >= m->cand && best <= (unsigned)m->cand + 1;
        m->streak = !stands ? 0 : same ? m->streak + 1 : 1;
        m->cand = (uint8_t)best;
        if (m->streak < START_FRAMES)
            return false;
        m->flags = FOLLOWING | MARK;
        m->tone = (uint8_t)best;
        m->level = power[best];
        m->count = 0;
        m->runs[0] = START_FRAMES;
        m->other = 0;
        return false;
    }

    const float p = power[m->tone];
    /* Half the amplitude: a frame half in a mark counts */
    const bool mark = p > 0.25f * m->level && p > PURE_MARK * energy
                   && p > min * min / 4;
    if (mark)
        m->level += (p - m->level) * 0.2f;

    /* Another tone, while ours is silent: a wrong one was taken */
    if (stands && !mark
        && (best > (unsigned)m->tone + 1 || best + 1 < m->tone))
        m->other++;
    else if (mark)
        m->other = 0;

    uint8_t *run = &m->runs[m->count];
    if (mark == !!(m->flags & MARK)) {
        /* A frame that said otherwise was nothing */
        const unsigned len = *run + ((m->flags & TURNING) ? 2u : 1u);
        *run = (uint8_t)(len > 255 ? 255 : len);
        m->flags &= ~TURNING;
    } else if (!(m->flags & TURNING)) {
        m->flags |= TURNING;
    } else {
        /* Two in a row */
        m->flags ^= MARK | TURNING;
        /* A long one starts over, so that its end is read */
        if ((m->flags & MARK) && m->count + 3 >= MORSE_RUNS) {
            m->count = 0;
            m->flags |= CUT;
            m->runs[0] = 2;
        } else {
            m->runs[++m->count] = 2;
        }
    }

    if (m->other > 8 || (!(m->flags & MARK) && m->runs[m->count] >= GAP_END)) {
        /* Without the silence that ends it */
        return finish(m, m->count + !!(m->flags & MARK), id);
    }
    return false;
}

bool morse_feed(struct morse *m, const int16_t *samples, size_t n, char *id)
{
    bool got = false;
    for (size_t i = 0; i < n; i++) {
        /* Without the resting level of what it came from */
        m->dc += ((float)samples[i] - m->dc) * (1.0f / 256);
        const float x = (float)samples[i] - m->dc;
        m->energy += x * x;
        for (unsigned k = 0; k < MORSE_BINS; k++) {
            const float s = x + COEFF(k) * m->s1[k] - m->s2[k];
            m->s2[k] = m->s1[k];
            m->s1[k] = s;
        }
        if (++m->n == MORSE_FRAME) {
            m->n = 0;
            got = frame(m, id) || got;
        }
    }
    return got;
}

bool morse_flush(struct morse *m, char *id)
{
    if (!(m->flags & FOLLOWING))
        return false;
    /* A mark at the end counts, silence does not */
    return finish(m, m->count + !!(m->flags & MARK), id);
}
