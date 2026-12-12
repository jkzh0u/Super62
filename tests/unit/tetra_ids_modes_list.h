/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Identity list for the test of filters TETRA identities are not in, as
 * those of only NXDN or P25 talkgroups (tests/unit/tetra_ids_modes.cpp)
 */

TETRA_FILTER(SUBWAY, "Subway")
TETRA_FILTER(RAIL, "Rail")
TETRA_FILTER(CONTROL, "Control")

TETRA_ID(60002, "Red Alarm", TF_EVERY | TF_ALARM)
TETRA_ID(101011, "Transit Control", TF(CONTROL))
TETRA_ID(100010, "Line1 Line Calls", TF(SUBWAY))
