/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef KERNEL_H
#define KERNEL_H

#include <stddef.h>
#include <stdint.h>

/** Priorities: the lowest number runs first */
#define KERNEL_PRIO_SPEECH 0 /* A little each 8 ms, or the speaker stutters */
#define KERNEL_PRIO_RTX 1
#define KERNEL_PRIO_MAIN 2
#define KERNEL_PRIO_DECODER 2 /* DMR's speech: half the time, in turns */
#define KERNEL_PRIO_UI 3
#define KERNEL_PRIO_SEARCH 4 /* The RTX thread while it reads one frequency after another */

/** Start the 1 ms tick: delays work from here on */
void kernel_startTick(void);

/**
 * Run a function as the first thread, on the stack of the linker script's
 * _main_stack. Does not return.
 */
void kernel_start(void *(*entry)(void *));

/**
 * Stack a thread has never used, for the self test: by order of creation.
 *
 * @return bytes, or -1 if there is no such thread.
 */
int kernel_stackFree(unsigned thread);

/** Another priority for the calling thread. */
void kernel_setPriority(int priority);

/** Called every millisecond from the tick interrupt; the target's */
void platform_tick(void);

#endif /* KERNEL_H */
