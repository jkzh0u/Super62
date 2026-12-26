/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef M17_CALLS_H
#define M17_CALLS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The M17 calls heard since the mode started (CONFIG_M17_CALLS), for the UI:
 * who called whom, and when.
 */

/** A call is shown this long after it ended, ms */
#define M17_CALL_HANG_MS 3000
#define M17_CALLS 8

struct m17Call {
    char src[10]; /**< The callsign that talks */
    char dst[10]; /**< Who to: a callsign, a reflector's module or ALL */
    char via[10]; /**< The relay it came through, empty for none */
    char text[24]; /**< The start of the text sent with it, empty for none */
    uint8_t can; /**< Channel access number */
    bool active;
    long long start; /**< Tick it started */
    long long last;  /**< Tick it was last heard */
};

/**
 * The calls heard, the last one first (UI).
 *
 * @param out: destination.
 * @param max: how many it has room for.
 * @return how many there are in it; none while M17 is not received.
 */
size_t m17Calls_get(struct m17Call *out, size_t max);

/* For the M17 mode, on the rtx thread */

/** The mode starts or ends: its calls' memory is only then its own */
void m17Calls_start(void);
void m17Calls_stop(void);

/** A call is heard: a new one, or more of the one on */
void m17Calls_heard(const char *src, const char *dst, const char *via,
                    const char *text, uint8_t can);

/** The signal is gone */
void m17Calls_end(void);

#ifdef __cplusplus
}
#endif

#endif /* M17_CALLS_H */
