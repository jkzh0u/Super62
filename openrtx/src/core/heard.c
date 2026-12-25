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

static struct heardEntry now_; /* The signal being received */
static long long since;
static bool receiving;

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

void heard_update(bool open, uint32_t hz, const char *name, rssi_t rssi,
                  long long now)
{
    if (receiving && (!open || hz != now_.hz)) {
        receiving = false;
        now_.when = now;
        if (now - since >= HEARD_MIN_MS)
            add(&now_);
    }
    if (!open)
        return;
    if (!receiving) {
        receiving = true;
        since = now;
        now_.hz = hz;
        now_.rssi = rssi;
        snprintf(now_.name, sizeof(now_.name), "%s", name);
    } else if (rssi > now_.rssi) {
        now_.rssi = rssi;
    }
}

const struct heardEntry *heard_get(unsigned n)
{
    return (n < count) ? &list[n] : NULL;
}
