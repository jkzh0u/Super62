/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/POCSAG/Pocsag.h"
#include <string.h>

#define SYNC 0x7CD215D8u
#define IDLE 0x7A89C197u
#define BATCH 16        /* Codewords between two syncs, two to a frame */
#define SYNC_ERRORS 2
#define NEXT_ERRORS 6   /* Where one is due */
#define LOST 0.0039193f /* 1 - exp(-2 pi 15 / POCSAG_RATE) */

static const uint16_t bauds[POCSAG_SPEEDS] = { 512, 1200, 2400 };

void pocsag_init(struct pocsag *p)
{
    memset(p, 0, sizeof(*p));
    for (int i = 0; i < POCSAG_SPEEDS; i++) {
        struct pocsagSpeed *s = &p->speed[i];
        s->window = (uint8_t)((POCSAG_RATE + bauds[i] / 2) / bauds[i]);
        s->step = (uint32_t)((uint64_t)bauds[i] * 4294967296u / POCSAG_RATE);
    }
}

/* The remainder of the BCH(31,21) code, over the word without its parity */
static uint32_t syndrome(uint32_t word)
{
    uint32_t r = word >> 1;
    for (int i = 30; i >= 10; i--)
        if (r >> i & 1)
            r ^= 0x769u << (i - 10);
    return r;
}

static bool odd(uint32_t word)
{
    return __builtin_popcount(word) & 1;
}

bool pocsag_correct(uint32_t *word)
{
    const uint32_t wrong = syndrome(*word);
    if (wrong == 0) {
        *word ^= odd(*word); /* The parity bit alone */
        return true;
    }
    uint32_t each[31];
    for (int i = 0; i < 31; i++) {
        each[i] = syndrome(2u << i);
        if (each[i] == wrong) {
            *word ^= 2u << i;
            *word ^= odd(*word);
            return true;
        }
    }
    for (int i = 1; i < 31; i++)
        for (int k = 0; k < i; k++)
            if ((each[i] ^ each[k]) == wrong) {
                *word ^= (2u << i) | (2u << k);
                /* A third one, then */
                return !odd(*word);
            }
    return false;
}

/** The i-th group of `width` bits, the lowest sent first */
static uint8_t group(const struct pocsagSpeed *s, unsigned i, unsigned width)
{
    uint8_t v = 0;
    for (unsigned k = 0; k < width; k++) {
        const unsigned at = i * width + k;
        v |= (uint8_t)((s->data[at / 8] >> (7 - at % 8) & 1) << k);
    }
    return v;
}

/** @return how many of a hundred characters are not text */
static unsigned letters(const struct pocsagSpeed *s, char *text)
{
    const unsigned n = s->length / 7u;
    unsigned count = 0, bad = 0, seen = 0;
    for (unsigned i = 0; i < n && count < POCSAG_TEXT - 1; i++) {
        const uint8_t c = group(s, i, 7);
        /* The end, or what fills the last codeword */
        if (c == 0x03 || c == 0x04 || c == 0x17 || c == 0)
            break;
        seen++;
        if (c == '\r' || c == '\n' || c == '\t') {
            if (count > 0 && text[count - 1] != ' ')
                text[count++] = ' ';
        } else if (c >= 0x20 && c < 0x7F) {
            text[count++] = (char)c;
        } else {
            bad++;
        }
    }
    while (count > 0 && text[count - 1] == ' ')
        count--;
    text[count] = '\0';
    return (count == 0) ? 100 : bad * 100 / seen;
}

/** @return how many of a hundred digits are not for a number */
static unsigned digits(const struct pocsagSpeed *s, char *text)
{
    static const char set[] = "0123456789*U -)(";
    const unsigned n = s->length / 4u;
    unsigned count = 0, bad = 0;
    for (unsigned i = 0; i < n && count < POCSAG_TEXT - 1; i++) {
        const char c = set[group(s, i, 4)];
        text[count++] = c;
        bad += (c == '*' || c == 'U');
    }
    /* Spaces fill the last codeword */
    while (count > 0 && text[count - 1] == ' ')
        count--;
    text[count] = '\0';
    return (count == 0) ? 100 : bad * 100 / count;
}

/** The message in progress is over. @return true if there was one. */
static bool finish(struct pocsagSpeed *s, uint16_t baud, bool cut,
                   struct pocsagPage *page)
{
    if (!s->open)
        return false;
    s->open = false;
    page->address = s->address;
    page->baud = baud;
    page->function = s->function;
    page->cut = cut || s->damaged || s->length + 20u > sizeof(s->data) * 8;
    page->kind = POCSAG_TONE;
    page->text[0] = '\0';
    if (s->length == 0)
        return true;

    /* Function 0 is for numbers and 3 for letters, but not all keep to it:
     * what makes no sense as one is the other */
    const bool number = s->function == 0;
    const unsigned bad = number ? digits(s, page->text) :
                                  letters(s, page->text);
    page->kind = number ? POCSAG_NUMBER : POCSAG_LETTERS;
    if (bad > 10) {
        const unsigned other = number ? letters(s, page->text) :
                                        digits(s, page->text);
        if (other < bad) {
            page->kind = number ? POCSAG_LETTERS : POCSAG_NUMBER;
        } else if (number) {
            digits(s, page->text);
        } else {
            letters(s, page->text);
        }
    }
    return true;
}

/** A codeword of the batch, by its place in it. @return true at an end. */
static bool take(struct pocsagSpeed *s, uint32_t word, uint8_t place,
                 uint16_t baud, struct pocsagPage *page)
{
    if (!pocsag_correct(&word)) {
        /* Its bits as they are: most are right. An address is lost */
        if (!s->open)
            return false;
        s->damaged = true;
        word |= 1u << 31;
    }
    if (word == IDLE)
        return finish(s, baud, false, page);
    if (!(word >> 31)) {
        const bool ended = finish(s, baud, false, page);
        s->open = true;
        s->damaged = false;
        s->address = (word >> 13 << 3) | (place / 2u);
        s->function = (uint8_t)(word >> 11 & 3);
        s->length = 0;
        memset(s->data, 0, sizeof(s->data));
        return ended;
    }
    if (!s->open || s->length + 20u > sizeof(s->data) * 8)
        return false;
    for (int i = 30; i >= 11; i--, s->length++)
        s->data[s->length / 8] |= (uint8_t)((word >> i & 1)
                                            << (7 - s->length % 8));
    return false;
}

static bool bit(struct pocsagSpeed *s, uint8_t b, uint16_t baud,
                struct pocsagPage *page)
{
    s->shift = s->shift << 1 | b;
    if (!s->synced) {
        const int off = __builtin_popcount(s->shift ^ SYNC);
        if (off > SYNC_ERRORS && off < 32 - SYNC_ERRORS)
            return false;
        s->synced = true;
        s->inverted = off > 16;
        s->word = 0;
        s->bits = 0;
        return false;
    }
    if (++s->bits < 32)
        return false;
    s->bits = 0;
    const uint32_t word = s->inverted ? ~s->shift : s->shift;
    if (s->word < BATCH)
        return take(s, word, s->word++, baud, page);

    s->word = 0;
    if (__builtin_popcount(word ^ SYNC) <= NEXT_ERRORS)
        return false;
    /* The transmission is over: a message can end with it */
    s->synced = false;
    return finish(s, baud, false, page);
}

bool pocsag_sample(struct pocsag *p, float sample, struct pocsagPage *page)
{
    bool ended = false;
    p->last[p->at] = sample;
    for (int i = 0; i < POCSAG_SPEEDS; i++) {
        struct pocsagSpeed *s = &p->speed[i];
        const unsigned size = POCSAG_WINDOW + 1;
        s->sum += sample - p->last[(p->at + size - s->window) % size];
        /* The lower frequency is a 1. A receiver off its frequency doesn't
         * matter: the high-passes take that off for good. */
        const float in = s->sum / s->window;
        const float v = in + s->lost1 + s->lost2;
        const uint8_t level = v < 0;
        const float sent = level ? -s->size : s->size;
        s->lost1 += (sent - s->lost1) * LOST;
        s->lost2 += (sent - s->lost1 - s->lost2) * LOST;

        const int32_t before = s->phase;
        s->phase = (int32_t)((uint32_t)s->phase + s->step);
        const bool now = before > 0 && s->phase < 0;
        if (now)
            /* Of what comes in: of v, it would keep itself up */
            s->size += ((in < 0 ? -in : in) * 1.1f - s->size) * (1.0f / 64);
        if (level != s->level) {
            s->level = level;
            s->phase -= s->phase / (s->synced ? 16 : 10);
        }
        if (now && !ended)
            ended = bit(s, level, bauds[i], page);
        else if (now)
            bit(s, level, bauds[i], &(struct pocsagPage){ 0 });
    }
    if (++p->at > POCSAG_WINDOW)
        p->at = 0;
    if (p->at == 0) {
        /* What rounding leaves in the sums */
        for (int i = 0; i < POCSAG_SPEEDS; i++) {
            struct pocsagSpeed *s = &p->speed[i];
            s->sum = 0;
            for (unsigned k = 0; k < s->window; k++)
                s->sum += p->last[POCSAG_WINDOW - k];
        }
    }
    return ended;
}

bool pocsag_receiving(const struct pocsag *p)
{
    return p->speed[0].synced || p->speed[1].synced || p->speed[2].synced;
}
