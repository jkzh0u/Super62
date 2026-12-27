/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef ACARS_LIST_H
#define ACARS_LIST_H

#include <stddef.h>
#include <stdint.h>
#include "protocols/ACARS/Acars.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The messages heard, in one buffer: each takes only the room its text needs,
 * the oldest make way. One sent again is counted, not added; a block that goes
 * on from the one before is joined to it.
 */
#define ACARS_JOINED 660 /**< The longest text kept, three blocks */

struct acarsNote {
    uint16_t size; /**< Of the whole record, in the list */
    uint16_t id;   /**< A number of its own, above 0 */
    uint32_t hz;
    uint32_t at;     /**< Seconds */
    uint16_t length; /**< Of the text */
    int16_t rssi;    /**< dBm */
    uint8_t count;   /**< Times heard */
    uint8_t more;    /**< Its end is still to come, or was not heard */
    uint8_t joined;  /**< Blocks after the first were added */
    char block;
    char reg[8];
    char label[3];
    char number[5]; /**< Of an aircraft's message, else empty */
    char flight[7]; /**< Empty if it has none */
};

struct acarsList {
    uint16_t room; /**< Bytes after this */
    uint16_t used;
    uint16_t count;
    uint16_t nextId;
    /* The records follow, the oldest first */
};

/** An empty list in `size` bytes, aligned to 4 */
void acarsList_init(struct acarsList *l, size_t size);

void acarsList_add(struct acarsList *l, const struct acarsMessage *m,
                   uint32_t hz, int16_t rssi, uint32_t seconds);

/**
 * @param index: from 0, the last one heard first.
 * @param text: the message's text, set if there is one.
 * @return NULL if there are no more.
 */
const struct acarsNote *acarsList_get(const struct acarsList *l,
                                      unsigned index, const char **text);

/** @return what a label says, in a few words, or NULL */
const char *acars_meaning(const char *label);

#ifdef __cplusplus
}
#endif

#endif /* ACARS_LIST_H */
