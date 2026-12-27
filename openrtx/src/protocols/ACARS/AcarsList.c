/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/ACARS/AcarsList.h"
#include <string.h>

/* A block of the same message comes within this */
#define JOIN_SECONDS 90

static uint8_t *records(const struct acarsList *l)
{
    return (uint8_t *)(l + 1);
}

static char *textOf(const struct acarsNote *n)
{
    return (char *)(n + 1);
}

/* A record's size, its text's end included, in steps of 4 */
static unsigned sizeFor(unsigned length)
{
    return (sizeof(struct acarsNote) + length + 1 + 3) & ~3u;
}

void acarsList_init(struct acarsList *l, size_t size)
{
    memset(l, 0, sizeof(*l));
    l->room = (uint16_t)((size - sizeof(*l)) & ~3u);
}

static void reverse(uint8_t *p, unsigned n)
{
    for (unsigned i = 0; i < n / 2; i++) {
        const uint8_t t = p[i];
        p[i] = p[n - 1 - i];
        p[n - 1 - i] = t;
    }
}

/* Make a record the last one, without a copy of it elsewhere */
static struct acarsNote *toEnd(struct acarsList *l, struct acarsNote *n)
{
    uint8_t *p = (uint8_t *)n;
    const unsigned size = n->size;
    const unsigned rest = (unsigned)(records(l) + l->used - p);
    reverse(p, size);
    reverse(p + size, rest - size);
    reverse(p, rest);
    return (struct acarsNote *)(p + rest - size);
}

/* Drop the oldest until `more` bytes fit, never `keep` */
static struct acarsNote *makeRoom(struct acarsList *l, unsigned more,
                                  struct acarsNote *keep)
{
    while (l->used + more > l->room && l->count > 0) {
        struct acarsNote *first = (struct acarsNote *)records(l);
        if (first == keep)
            break;
        const unsigned size = first->size;
        memmove(records(l), records(l) + size, l->used - size);
        l->used -= size;
        l->count--;
        if (keep != NULL)
            keep = (struct acarsNote *)((uint8_t *)keep - size);
    }
    return keep;
}

/* What a block is to a record */
enum match {
    NEW,
    SAME, /**< The message again */
    PART, /**< One of the blocks of a joined one again */
    NEXT, /**< The block it goes on with */
};

static enum match match(const struct acarsNote *n,
                        const struct acarsMessage *m, const char *text,
                        unsigned length, const char *number, uint32_t seconds)
{
    if (strcmp(n->reg, m->reg) != 0 || strcmp(n->label, m->label) != 0)
        return NEW;
    if (n->length == length && memcmp(textOf(n), text, length) == 0)
        return SAME;
    /* An aircraft's blocks are numbered M01A, M01B, ... */
    const bool down = number[0] != '\0';
    if (seconds - n->at > JOIN_SECONDS
        || (down ? memcmp(n->number, number, 3) != 0 : n->number[0] != '\0'))
        return NEW;
    if (n->joined && length > 0 && strstr(textOf(n), text) != NULL)
        return PART;
    if (n->more
        && (down ? number[3] == n->number[3] + 1 : n->block != m->block))
        return NEXT;
    return NEW;
}

void acarsList_add(struct acarsList *l, const struct acarsMessage *m,
                   uint32_t hz, int16_t rssi, uint32_t seconds)
{
    char flight[7];
    char number[5] = "";
    const uint8_t from = acars_flight(m, flight);
    const char *text = m->text + from;
    const unsigned length = m->length - from;
    if (from != 0)
        memcpy(number, m->text, 4);

    /* The last record it belongs to */
    struct acarsNote *n = NULL;
    enum match is = NEW;
    uint8_t *p = records(l);
    for (unsigned i = 0; i < l->count; i++) {
        struct acarsNote *r = (struct acarsNote *)p;
        const enum match x = match(r, m, text, length, number, seconds);
        if (x != NEW) {
            n = r;
            is = x;
        }
        p += r->size;
    }
    unsigned add = length;

    if (n != NULL) {
        n = toEnd(l, n);
        if (is == NEXT) {
            if (n->length + add > ACARS_JOINED)
                add = ACARS_JOINED - n->length;
            const unsigned size = sizeFor(n->length + add);
            n = makeRoom(l, size - n->size, n);
            if (l->used + size - n->size <= l->room) {
                memcpy(textOf(n) + n->length, text, add);
                n->length += add;
                textOf(n)[n->length] = '\0';
                l->used += size - n->size;
                n->size = (uint16_t)size;
                n->more = m->more;
                n->joined = 1;
            }
        } else if (n->count < 255
                   && (is == SAME
                       || strncmp(textOf(n), text, length) == 0)) {
            n->count++; /* Once for all of its blocks */
        }
    } else {
        const unsigned size = sizeFor(length);
        if (size > l->room)
            return;
        makeRoom(l, size, NULL);
        n = (struct acarsNote *)(records(l) + l->used);
        memset(n, 0, size);
        n->size = (uint16_t)size;
        if (++l->nextId == 0)
            l->nextId = 1;
        n->id = l->nextId;
        n->count = 1;
        n->more = m->more;
        n->length = (uint16_t)length;
        strcpy(n->reg, m->reg);
        strcpy(n->label, m->label);
        strcpy(n->flight, flight);
        memcpy(textOf(n), text, length);
        l->used += size;
        l->count++;
    }
    /* A block of before doesn't change what comes next */
    if (is != PART) {
        n->block = m->block;
        memcpy(n->number, number, sizeof(n->number));
    }
    n->hz = hz;
    n->rssi = rssi;
    n->at = seconds;
}

const struct acarsNote *acarsList_get(const struct acarsList *l,
                                      unsigned index, const char **text)
{
    if (index >= l->count)
        return NULL;
    const uint8_t *p = records(l);
    for (unsigned i = l->count - 1 - index; i > 0; i--)
        p += ((const struct acarsNote *)p)->size;
    const struct acarsNote *n = (const struct acarsNote *)p;
    *text = textOf(n);
    return n;
}

const char *acars_meaning(const char *label)
{
    /* The common ones of ARINC 620 */
    static const struct {
        char label[3];
        const char *says;
    } labels[] = {
        { "_d", "Nothing to report" },  { "Q0", "Link test" },
        { "H1", "Avionics message" },   { "5Z", "Airline message" },
        { "SA", "Data links status" },  { "QA", "Left the gate" },
        { "QB", "Took off" },           { "QC", "Landed" },
        { "QD", "Arrived at the gate" }, { "5U", "Weather request" },
        { "B9", "ATIS request" },       { "A9", "ATIS" },
        { "C1", "For the printer" },
    };
    for (unsigned i = 0; i < sizeof(labels) / sizeof(labels[0]); i++)
        if (strcmp(label, labels[i].label) == 0)
            return labels[i].says;
    /* 10 to 4~ are the airlines' to use */
    if (label[0] == '1' || label[0] == '3')
        return "Airline's own";
    return NULL;
}
