/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* What the core asks for and this radio has not got */

#include <math.h>
#include <string.h>
#include <malloc.h>
#include "core/audio_codec.h"
#include "core/memory_profiling.h"
#include "interfaces/audio.h"
#include "interfaces/radio.h"
#include "kernel.h"

/* Codec2 is not built (but with M17): TETRA's decoder speaks the voice
 * prompts */
#ifndef CONFIG_M17

void codec_init()
{
}

void codec_setMicGain(int8_t steps)
{
    (void)steps;
}

bool codec_startDecode(const pathId path)
{
    (void)path;
    return false;
}

void codec_stop(const pathId path)
{
    (void)path;
}

int codec_pushFrame(const uint8_t *frame, const bool blocking)
{
    (void)frame;
    (void)blocking;
    return -1;
}

#endif

/* The microphone is not used yet */
void audio_setMicMonitor(bool on)
{
    (void)on;
}

/* A search waits spinning, for its timing: below the keys and the screen,
 * which would get no time from it */
void radio_sweepPriority(bool on)
{
    kernel_setPriority(on ? KERNEL_PRIO_SEARCH : KERNEL_PRIO_RTX);
}

/* The heap is what the linker script leaves; next to nothing uses it */

extern char _heap[], _heap_end[];
void *_sbrk(int incr);

unsigned int getHeapSize()
{
    return (unsigned)(_heap_end - _heap);
}

/* newlib takes the heap a page at a time: count what is free in there too */
unsigned int getCurrentFreeHeap()
{
    return (unsigned)(_heap_end - (char *)_sbrk(0)) + mallinfo().fordblks;
}

/* In place of newlib's strstr, which is built for speed: what is looked
 * through here is a line of text (the Makefile's --wrap=strstr) */
char *__wrap_strstr(const char *text, const char *find)
{
    const size_t n = strlen(find);
    if (n == 0)
        return (char *)text;
    for (; (text = strchr(text, find[0])) != NULL; text++)
        if (strncmp(text, find, n) == 0)
            return (char *)text;
    return NULL;
}

/* Likewise the double sine and cosine, 5 KB of them: they only make tables of
 * floats (the DMR, YSF and pffft filters), and these are as near */
double __wrap_sin(double x)
{
    return (double)sinf((float)x);
}

double __wrap_cos(double x)
{
    return (double)cosf((float)x);
}
