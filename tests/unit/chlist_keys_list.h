/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * A channel list with privacy keys, for tests/unit/chlist_keys.cpp: built
 * by scripts/chlist.py only (KEY is not a C macro).
 */

DMR_CHANNEL("Home", 462700000, "")                          /* 0 */
DMR_CHANNEL("Fire Dispatch", 453100000, "", RX_ONLY)        /* 1 */
ZONE("GO")
NXDN_CHANNEL("GO CN Tower", 160560000, CC)                  /* 2 */
NXDN_CHANNEL("GO1 Barrie", 160890000, TRUNK)                /* 3 */
ZONE("OnQ")
NXDN_CHANNEL("OnQ Site", 422475000)                         /* 4 */
ZONE()
NXDN_CHANNEL("A channel name thirty-four chars", 422500000) /* 5 */
NXDN_ID(100, "Yard")

/* Every NXDN channel, key ID 1 */
KEY(NXDN, SCRAMBLER, 1, 1234)
/* The GO system, both its channels, but GO1 Barrie has its own */
KEY(NXDN, SCRAMBLER, 1, 777, "GO*")
KEY(NXDN, SCRAMBLER, 1, 4321, "GO1 Barrie")
KEY(NXDN, SCRAMBLER, 2, 0x1a2b, "OnQ Site")
KEY(DMR, BP, 0, 7, "Fire Dispatch")
KEY(DMR, BP, 0, 3)
ZONE("GO")
DMR_CHANNEL("GO Simplex", 462725000, "")                    /* 6 */
ZONE()
CPS_CHANNEL("TETRA Cell", 420000000, OPMODE_TETRA)          /* 7 */
P25_CHANNEL("P25 Simplex", 462700000, TX, 37270, 11629)     /* 8 */

/* A TETRA TEA key for every channel, 80 bits */
KEY(TETRA, TEA1, 0, 00112233445566778899)
/* A P25 AES-256 key for the P25 channel, 256 bits */
KEY(P25, AES256, 5, 0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef, "P25 Simplex")
