/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* What the core asks for and this radio has not got */

#include <malloc.h>
#include "core/memory_profiling.h"
#include "interfaces/audio.h"
#include "interfaces/radio.h"

/* The microphone is not used yet */
void audio_setMicMonitor(bool on)
{
    (void)on;
}

/* For the C62's threads, all of one priority: not done here */
void radio_sweepPriority(bool on)
{
    (void)on;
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
