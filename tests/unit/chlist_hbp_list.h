/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* A channel list with Hytera Basic Privacy keys, for chlist_hbp.cpp */

DMR_CHANNEL("Home", 462700000, "")                          /* 0 */
DMR_CHANNEL("Hytera 40", 462650000, "")                     /* 1 */
DMR_CHANNEL("Hytera 128", 462675000, "")                    /* 2 */
DMR_CHANNEL("Hytera 256", 462687500, "")                    /* 3 */

KEY(DMR, BP, 0, 7)
KEY(DMR, HBP, 0, 0123456789, "Hytera 40")
KEY(DMR, HBP, 0, 101112131415161718191a1b1c1d1e1f, "Hytera 128")
KEY(DMR, HBP, 0, a0a1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebf, "Hytera 256")
