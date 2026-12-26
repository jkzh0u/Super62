/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include "protocols/M17/M17Calls.h"

#ifdef CONFIG_M17_CALLS
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include "interfaces/delays.h"

#ifdef CONFIG_MODE_SECTION
/* In the RAM of the digital modes' receivers, there only while M17 is on */
static struct m17Call calls[M17_CALLS] CONFIG_MODE_SECTION("m17");
#else
static struct m17Call calls[M17_CALLS];
#endif
static uint8_t count;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;

size_t m17Calls_get(struct m17Call *out, size_t max)
{
    pthread_mutex_lock(&mutex);
    const size_t n = (count < max) ? count : max;
    memcpy(out, calls, n * sizeof(calls[0]));
    pthread_mutex_unlock(&mutex);
    return n;
}

void m17Calls_start(void)
{
    pthread_mutex_lock(&mutex);
    count = 0;
    pthread_mutex_unlock(&mutex);
}

void m17Calls_stop(void)
{
    m17Calls_start();
}

void m17Calls_heard(const char *src, const char *dst, const char *via,
                    const char *text, uint8_t can)
{
    const long long now = getTick();

    pthread_mutex_lock(&mutex);
    struct m17Call *c = &calls[0];
    if (count == 0 || !c->active || strncmp(c->src, src, sizeof(c->src)) != 0
        || strncmp(c->dst, dst, sizeof(c->dst)) != 0) {
        /* A fade in the middle of a call is still that call */
        const bool same = count > 0 && now - c->last < M17_CALL_HANG_MS
                       && strncmp(c->src, src, sizeof(c->src)) == 0
                       && strncmp(c->dst, dst, sizeof(c->dst)) == 0;
        if (!same) {
            memmove(calls + 1, calls, (M17_CALLS - 1) * sizeof(calls[0]));
            memset(c, 0, sizeof(*c));
            snprintf(c->src, sizeof(c->src), "%s", src);
            snprintf(c->dst, sizeof(c->dst), "%s", dst);
            c->start = now;
            if (count < M17_CALLS)
                count++;
        }
        c->active = true;
    }
    c->last = now;
    c->can = can;
    snprintf(c->via, sizeof(c->via), "%s", via);
    if (text[0] != '\0')
        snprintf(c->text, sizeof(c->text), "%s", text);
    pthread_mutex_unlock(&mutex);
}

void m17Calls_end(void)
{
    pthread_mutex_lock(&mutex);
    if (count > 0)
        calls[0].active = false;
    pthread_mutex_unlock(&mutex);
}
#endif
