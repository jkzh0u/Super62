/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* What the core asks for and this radio has not got */

#include <malloc.h>
#include "core/audio_codec.h"
#include "core/memory_profiling.h"
#include "interfaces/audio.h"
#include "interfaces/radio.h"
#include "kernel.h"

/* Codec2 is not built: TETRA's decoder speaks the voice prompts */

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
