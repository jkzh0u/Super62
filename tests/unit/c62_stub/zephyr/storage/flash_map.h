/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* Host stand-in for Zephyr, for the C62 flash tests */
#pragma once

/* As in platform/targets/c62/c62.dts */
#define OFFSET_channel_list_partition 0x2c0000
#define SIZE_channel_list_partition 0x10000
#define OFFSET_channel_edit_partition 0x320000
#define SIZE_channel_edit_partition 0x20000
#define FIXED_PARTITION_OFFSET(label) OFFSET_##label
#define FIXED_PARTITION_SIZE(label) SIZE_##label
#define FIXED_PARTITION_DEVICE(label) ((const struct device *)0)
