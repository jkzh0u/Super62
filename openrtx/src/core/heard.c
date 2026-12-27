/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/heard.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* Shorter than this is a click, not a station */
#define HEARD_MIN_MS 300

static struct heardEntry list[HEARD_MAX];
static unsigned count;

/* The signal each receiver has */
static struct {
    struct heardEntry now;
    uint32_t since;
    bool receiving;
} on[HEARD_RECEIVERS];

static void add(const struct heardEntry *e)
{
    /* Its old entry goes, or else the oldest one */
    unsigned at = 0;
    while (at < count && list[at].hz != e->hz)
        at++;
    if (at == HEARD_MAX)
        at--;
    else if (at == count)
        count++;
    memmove(&list[1], &list[0], at * sizeof(list[0]));
    list[0] = *e;
}

void heard_update(unsigned receiver, bool open, uint32_t hz, const char *name,
                  rssi_t rssi, long long now)
{
    struct heardEntry *e = &on[receiver].now;
    if (on[receiver].receiving && (!open || hz != e->hz)) {
        on[receiver].receiving = false;
        e->when = now;
        if ((uint32_t)now - on[receiver].since >= HEARD_MIN_MS)
            add(e);
    }
    if (!open)
        return;
    if (!on[receiver].receiving) {
        on[receiver].receiving = true;
        on[receiver].since = now;
        e->hz = hz;
        e->rssi = rssi;
        snprintf(e->name, sizeof(e->name), "%s", name);
    } else if (rssi > e->rssi) {
        e->rssi = rssi;
    }
}

const struct heardEntry *heard_get(unsigned n)
{
    return (n < count) ? &list[n] : NULL;
}
