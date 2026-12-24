/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* A channel list with dPMR channels, for chlist_dpmr.cpp */

DPMR_CHANNEL("Any code", 446103125)
ZONE("dPMR446")
DPMR_CHANNEL("Code 0", 446109375, CC(0))
DPMR_CHANNEL("Code 63", 446115625, CC(63))
ZONE()
NXDN_CHANNEL("Code 0", 460100000)
DPMR_CHANNEL("Sends", 446121875, TX)
DPMR_CHANNEL("Sends to", 446128125, CC(52), TO("123456*"), TX)
DPMR_CHANNEL("Repeater", 453000000, TX(458000000), CC(7), TO("#01FFFF"))
KEY(DPMR, SCRAMBLER, 0, 1234, "Code 0")
KEY(NXDN, SCRAMBLER, 1, 4321, "Code 0")
