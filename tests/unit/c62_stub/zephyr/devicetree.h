/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* Host stand-in for Zephyr, for the C62 flash tests */
#pragma once
#include <stdint.h>

/* The flash, 4 MB of RAM in the test */
extern uint8_t fakeFlash[];
#define DT_NODELABEL(label) 0
#define DT_REG_ADDR(node) ((uintptr_t)fakeFlash)
