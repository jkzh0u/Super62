/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The speech encoder's memory on the RT-950 Pro (make DMR_TX=1). The extra
 * memory has no room to keep it: it shares the speech decoder's, which is
 * stopped while sending, and it is cleared and handed out again for each
 * call, from the start: rt950_encoderReset(), then the encoder's own
 * allocations.
 */

#include <string.h>
#include "rt950_encalloc.h"

static uint8_t encoderMemory[37632] /* What it asks for in all */
    __attribute__((section(".bss.extra.txenc"), aligned(16)));
static size_t used;
static bool opening;

void rt950_encoderReset(void)
{
    used = 0;
    opening = true;
}

void rt950_encoderOpened(void)
{
    opening = false;
}

/*
 * The FFT's plans, which the encoder has pffft make as it is opened, come
 * through mbelib-neo's own allocator (openrtx_alloc.c), whose pool is the
 * decoder's: while the encoder is being opened they go here too
 * (--wrap=mbe_openrtx_malloc).
 */
void *__real_mbe_openrtx_malloc(size_t n);
void *__wrap_mbe_openrtx_malloc(size_t n)
{
    return opening ? rt950_encoderAlloc(1, n) : __real_mbe_openrtx_malloc(n);
}

void *rt950_encoderAlloc(size_t n, size_t size)
{
    if (n == 0 || size > sizeof(encoderMemory) / n)
        return NULL;
    const size_t bytes = (n * size + 15u) & ~(size_t)15;
    if (bytes > sizeof(encoderMemory) - used)
        return NULL;
    void *p = &encoderMemory[used];
    used += bytes;
    memset(p, 0, bytes);
    return p;
}
