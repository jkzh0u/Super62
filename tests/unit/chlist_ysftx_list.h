/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* A channel list with YSF and P25 repeaters (and D-STAR simplex), for
 * chlist_ysftx.cpp */

YSF_CHANNEL("YSF Simplex", 438950000)
YSF_CHANNEL("YSF Tx", 438950000, TX)
YSF_CHANNEL("YSF Rptr", 438950000, TX(431350000))
DSTAR_CHANNEL("DS Simplex", 439000000)
DSTAR_CHANNEL("DS Tx", 439000000, TX)
P25_CHANNEL("P25 Rptr", 851000000, TX(806000000))
