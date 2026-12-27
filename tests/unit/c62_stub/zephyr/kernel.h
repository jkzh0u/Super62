/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* What the C62 drivers under test use of Zephyr, on the host */
#ifndef C62_STUB_KERNEL_H
#define C62_STUB_KERNEL_H

#include <stdio.h>

#define printk printf
#define k_usleep(us) ((void)(us))
#define k_msleep(ms) ((void)(ms))
#define BUILD_ASSERT(cond, msg) _Static_assert(cond, msg)
#ifndef MIN
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#endif

#endif /* C62_STUB_KERNEL_H */
