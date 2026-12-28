/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* Forced into mbelib-neo's encoder on the RT-950 Pro: see dmr_txenc_rt950.c */

#ifndef RT950_ENCALLOC_H
#define RT950_ENCALLOC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

void rt950_encoderReset(void);
void rt950_encoderOpened(void);
void *rt950_encoderAlloc(size_t n, size_t size);

#ifdef RT950_ENCODER_SOURCE
#undef calloc
#define calloc(n, s) rt950_encoderAlloc(n, s)
#undef malloc
#define malloc(n) rt950_encoderAlloc(1, n)
#undef free
#define free(p) ((void)(p))
#endif

#endif /* RT950_ENCALLOC_H */
