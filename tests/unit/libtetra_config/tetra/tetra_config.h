/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * libtetra's configuration for the unit tests that build its sources with
 * decryption (CMake generates it for the radio; the header in its source
 * tree has crypto off).
 */
#ifndef TETRA_CONFIG_H
#define TETRA_CONFIG_H

#define TETRA_ENABLE_CRYPTO 1
#define TETRA_TMO_MAX_SDU_BITS 2632
#define TETRA_DMO_MAX_SDU_BITS 2632
#define TETRA_TMO_MAX_CALLS 8
#define TETRA_SYNC_MAX_ERRORS 4
#define TETRA_UPLINK_DETECT 1
#define TETRA_UPLINK_DECODE 1

#endif /* TETRA_CONFIG_H */
