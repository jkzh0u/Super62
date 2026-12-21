/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef LOG_STORE_C62_H
#define LOG_STORE_C62_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Start keeping the TETRA log in flash (log_store partition): finds the
 * previous sessions, starts a new one, and starts the thread that copies
 * the log's lines to flash. Call after tetraLog_init().
 */
void logStore_init(void);

/**
 * Write what is still in RAM to flash now. For the power off: no sleeps, in
 * the caller's thread. Safe to call at any time.
 */
void logStore_flush(void);

#ifdef __cplusplus
}
#endif

#endif /* LOG_STORE_C62_H */
