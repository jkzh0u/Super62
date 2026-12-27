/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SSTV_TX_H
#define SSTV_TX_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Sending a saved picture as SSTV, in FM (CONFIG_SSTV_TX). The tones come
 * from the radio chip's generator, set from a timer's interrupt, so there is
 * no audio to keep: only the row of the picture being sent and the next one.
 * The FM mode keys the transmitter as for PTT, with all of PTT's checks and
 * its time limit; this only says when, and what tone.
 */

enum sstvTxMode { SSTV_TX_ROBOT36, SSTV_TX_MARTIN1, SSTV_TX_MODES };

const char *sstvTx_name(uint8_t mode);
/** How long one takes, ms */
uint32_t sstvTx_ms(uint8_t mode);

/* The screen, from which alone one is sent. While it is open PTT sends no
 * voice; after it, not until PTT has been let go. */
void sstvTx_open(void);
void sstvTx_close(void); /**< Stops a send */

/** Ask for a saved picture to be sent. @return false if not from here */
bool sstvTx_start(uint8_t slot, uint8_t rows, uint8_t mode);
/** End a send; `why` is what sstvTx_result() then says */
void sstvTx_stop(const char *why);
bool sstvTx_sending(void);
/** How the last one ended; NULL while none did since the screen opened */
const char *sstvTx_result(void);
uint8_t sstvTx_percent(void);

/* The rtx thread's */

/** @return the PTT that FM may act on; pressed, a send stops */
bool sstvTx_ptt(bool ptt);
/** Read the rows needed next, and see whether it is over */
void sstvTx_pump(void);

/** The timer's interrupt: the tone `us` after the start, 0 once over */
uint16_t sstvTx_tone(uint32_t us);

#ifdef __cplusplus
}
#endif

#endif /* SSTV_TX_H */
