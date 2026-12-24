/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* TETRA names after the edits of chlist_edit.cpp (chlist_edit_tetra_a.h) */

DMR_CHANNEL("Simplex", 441000000, "")
DMR_ID(91, "Worldwide")
TETRA_FILTER(BUSES, "Buses")
TETRA_FILTER(RAIL, "Rail")
TETRA_ID(60002, "Red Alarm", TF_EVERY | TF_ALARM)
TETRA_ID(111, "Bus One", TF(BUSES) | TF_PRIORITY(15))
TETRA_ID(5398, "Dispatch", TF_ISSI)
TETRA_ID(7600, "Car 7600", TF_ISSI)
TETRA_ID(1, "New group", 0)
TETRA_ID(2, "New radio", TF_ISSI)
