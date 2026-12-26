/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The frequencies the VFO scan stopped on, newest first, until power off:
 * the list behind VFO scan > Found. No hardware in it, so that it can be
 * tested on the host.
 */

#ifndef SCAN_FOUND_H
#define SCAN_FOUND_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef SCAN_FOUND_MAX /* Fewer on a radio short of RAM */
#define SCAN_FOUND_MAX 16
#endif
#define SCAN_FOUND_WHO 28

struct scanFoundEntry {
    uint32_t hz;
    uint8_t mode;             /**< OPMODE_x it was heard in */
    uint16_t times;           /**< The scan stopped there this often */
    long long when;           /**< Tick it was last heard */
    char who[SCAN_FOUND_WHO]; /**< The last call named there, or "" */
};

struct scanFound {
    struct scanFoundEntry e[SCAN_FOUND_MAX]; /**< Newest first */
    uint8_t n;
    bool live; /**< Still tuned to the newest: scanFound_heard() */
};

/**
 * The scan stopped on a frequency: it goes to the top of the list, once for
 * each frequency and mode. A full list loses its oldest.
 */
static inline void scanFound_stop(struct scanFound *f, uint32_t hz,
                                  uint8_t mode, long long now)
{
    struct scanFoundEntry top;
    uint8_t i = 0;

    while (i < f->n && (f->e[i].hz != hz || f->e[i].mode != mode))
        i++;
    if (i < f->n) {
        top = f->e[i];
    } else {
        memset(&top, 0, sizeof(top));
        top.hz = hz;
        top.mode = mode;
        if (f->n < SCAN_FOUND_MAX)
            f->n++;
        i = (uint8_t)(f->n - 1);
    }
    memmove(&f->e[1], &f->e[0], i * sizeof(f->e[0]));
    if (top.times < UINT16_MAX)
        top.times++;
    top.when = now;
    f->e[0] = top;
    f->live = true;
}

/**
 * On each update after a stop, whatever the scan does then: a call is often
 * named only a while after it is heard.
 *
 * @param hz, mode: tuned now. Another one ends it, until the next stop.
 * @param heard: a call is on, or the squelch open.
 * @param who: the call, "" or NULL if not named (yet): the last name stays.
 */
static inline void scanFound_heard(struct scanFound *f, uint32_t hz,
                                   uint8_t mode, bool heard, const char *who,
                                   long long now)
{
    if (!f->live)
        return;
    if (f->n == 0 || f->e[0].hz != hz || f->e[0].mode != mode) {
        f->live = false;
        return;
    }
    if (!heard)
        return;
    f->e[0].when = now;
    if (who != NULL && who[0] != '\0') {
        strncpy(f->e[0].who, who, SCAN_FOUND_WHO - 1);
        f->e[0].who[SCAN_FOUND_WHO - 1] = '\0';
    }
}

#ifdef __cplusplus
}
#endif

#endif /* SCAN_FOUND_H */
