/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* Scan lists (SL, SKIP) with zones, for tests/unit/chlist_scan.cpp */

FM_CHANNEL("A", 146520000, 146520000, 25000, 0, 0, SL(1))
ZONE("Home")
CPS_CHANNEL("B", 146540000, OPMODE_FM)
DMR_CHANNEL("C", 441000000, "1234567890", CC(1), SL(2))
FM_CHANNEL("D", 146580000, 146580000, 12500, 0, 0, SKIP)
ZONE()
M17_CHANNEL("E", 433475000, SL(15), SKIP)
