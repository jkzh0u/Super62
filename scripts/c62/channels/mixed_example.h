/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Example list with analog and digital channels, one file for Super62 (C62)
 * and Super950 (RT-950 Pro). The channels are made up: change every
 * frequency, code and number to your own before you transmit.
 * mixed_example.csv has the same channels as a CSV file (no names of
 * talkgroups or radios there).
 *
 *     C62:        python3 scripts/chlist.py mixed_example.h -o channels.bin
 *     RT-950 Pro: python3 scripts/rt950/mkbtf.py build_rt950/super950.bin \
 *                     super950.BTF --channels mixed_example.h
 *
 * Super950 has no M17: it passes the M17 channel over.
 */

/* Names shown in place of the numbers */
DMR_ID(9, "Local")
DMR_ID(1234001, "Sam")
NXDN_ID(100, "Club NXDN")
P25_TG(200, "Club P25")

ZONE("Town")
FM_CHANNEL("2m Calling", 146520000, 146520000, 25000, 0, 0)
FM_CHANNEL("Town Rptr", 443150000, 448150000, 12500, 1000, 1000)
/* Colour code 1, sent on timeslot 2 to the repeater's input */
DMR_CHANNEL("Town DMR", 438500000, "", CC(1), TS(2), TX(430900000))
DMR_CHANNEL("DMR Listen", 438600000, "", CC(3), RX_ONLY)
/* TX: transmits (C62), with talkgroup 200 and radio ID 1234001 */
P25_CHANNEL("Town P25", 444100000, TX(449100000), 200, 1234001, NAC(0x293))
NXDN_CHANNEL("Town NXDN", 444200000, TX(449200000))

ZONE("Hills")
DSTAR_CHANNEL("Hill DStar", 439100000, TX(431500000), RPT("N0CALL B"))
YSF_CHANNEL("Hill Fusion", 439200000, TX)
/* Without TX: receive only */
DPMR_CHANNEL("Hill dPMR", 446103125, CC(12))
M17_CHANNEL("Hill M17", 433475000)
CPS_CHANNEL("Hill TETRA", 425000000, OPMODE_TETRA)

ZONE()
FM_CHANNEL("Weather", 162550000, 0, 25000, 0, 0)
