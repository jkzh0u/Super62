/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_LOGSTORE_H
#define OPENRTX_LOGSTORE_H

/**
 * Portable part of the log kept in flash over a power off (the C62's
 * platform/drivers/NVM/log_store_c62.c): the layout of a sector, and
 * how the sector to continue in, and the order to send them in, are chosen.
 *
 * The area is a ring of sectors. A sector is a header, then log text
 * appended as the flash allows (in 4-byte words, over erased bytes). The
 * header says the sector is ours and its place in the ring; the text ends
 * where the erased bytes (0xff, never in the text) begin. A sector with no
 * valid header (never written, torn, or left over from something else that
 * was stored there) is empty.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LOGSTORE_SECTOR 4096u
#define LOGSTORE_SECTORS 16u
#define LOGSTORE_HDR 16u
/** A newest sector with less room than this is not continued in */
#define LOGSTORE_MIN_ROOM 256u
/** Start of the line that begins a session, then its boot number */
#define LOGSTORE_SESSION "--- session, boot "

/** What is known of each sector from its header */
struct logstoreRing {
    bool valid[LOGSTORE_SECTORS];
    uint32_t seq[LOGSTORE_SECTORS];
    uint32_t boot[LOGSTORE_SECTORS];
};

/**
 * Write the header of a sector.
 * @param out: LOGSTORE_HDR bytes.
 * @param seq: sequence number, increasing along the ring.
 * @param boot: number of the session that opens the sector.
 */
void logstore_hdrEncode(uint8_t *out, uint32_t seq, uint32_t boot);

/**
 * Read a sector header.
 * @param in: LOGSTORE_HDR bytes.
 * @return false if it is not one of ours (wrong magic or CRC).
 */
bool logstore_hdrDecode(const uint8_t *in, uint32_t *seq, uint32_t *boot);

/**
 * @return length of the text before the first erased byte.
 */
uint32_t logstore_used(const uint8_t *text, uint32_t max);

/**
 * @return true if all the bytes are erased.
 */
bool logstore_blank(const uint8_t *buf, uint32_t len);

/**
 * @return index of the newest valid sector, -1 if none.
 */
int logstore_newest(const struct logstoreRing *ring);

/**
 * @return index of the sector to start next, after the newest (0 if none).
 */
uint8_t logstore_nextIndex(const struct logstoreRing *ring);

/**
 * Valid sectors, oldest first.
 * @param order: LOGSTORE_SECTORS entries.
 * @return how many.
 */
unsigned logstore_order(const struct logstoreRing *ring, uint8_t *order);

/**
 * Whether to carry on in the newest sector: room left, and the text ends
 * on a word, with the rest of the sector erased.
 * @param text: the sector after its header.
 * @param used: logstore_used() of it.
 */
bool logstore_canContinue(const uint8_t *text, uint32_t used);

/**
 * Number of the last session started in the text (a LOGSTORE_SESSION line),
 * the sector's own if there is none.
 */
uint32_t logstore_lastBoot(const char *text, uint32_t len, uint32_t hdrBoot);

/**
 * @return false for lines not worth the flash: the statistics repeated
 * every second.
 */
bool logstore_keepLine(const char *line, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_LOGSTORE_H */
