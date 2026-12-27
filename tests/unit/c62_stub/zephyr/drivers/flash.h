/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* Host stand-in for Zephyr, for the C62 flash tests */
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct device;
int flash_read(const struct device *dev, long off, void *data, size_t len);
int flash_write(const struct device *dev, long off, const void *data,
                size_t len);
int flash_erase(const struct device *dev, long off, size_t len);

#ifdef __cplusplus
}
#endif
