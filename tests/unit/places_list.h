/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* A made-up list for tests/unit/places.cpp: channels with and without PLACE */

ZONE("Home")
FM_CHANNEL("Before any", 145000000, 145000000, 12500, 0, 0)
PLACE(43.6426, -79.3871)
FM_CHANNEL("Tower", 145430000, 144830000, 25000, 0, 1035)
FM_CHANNEL("Tower UHF", 444430000, 449430000, 25000, 0, 1035)
PLACE(43.8971, -78.8658)
DMR_CHANNEL("East", 443000000, "1234")
PLACE()
FM_CHANNEL("Nowhere", 146520000, 146520000, 25000, 0, 0)
ZONE("Away")
PLACE(-33.8688, 151.2093)
M17_CHANNEL("South", 439000000)
