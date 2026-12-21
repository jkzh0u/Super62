/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "core/logstore.h"

#define MAGIC 0x31474c54u /* "TLG1" */

static uint32_t crc32(const uint8_t *p, size_t n)
{
    uint32_t crc = 0xffffffffu;

    while (n--) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get32(const uint8_t *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

void logstore_hdrEncode(uint8_t *out, uint32_t seq, uint32_t boot)
{
    put32(out, MAGIC);
    put32(out + 4, seq);
    put32(out + 8, boot);
    put32(out + 12, crc32(out, 12));
}

bool logstore_hdrDecode(const uint8_t *in, uint32_t *seq, uint32_t *boot)
{
    if (get32(in) != MAGIC || get32(in + 12) != crc32(in, 12))
        return false;
    *seq = get32(in + 4);
    *boot = get32(in + 8);
    return true;
}

uint32_t logstore_used(const uint8_t *text, uint32_t max)
{
    uint32_t n = 0;

    while (n < max && text[n] != 0xff)
        n++;
    return n;
}

bool logstore_blank(const uint8_t *buf, uint32_t len)
{
    for (uint32_t i = 0; i < len; i++) {
        if (buf[i] != 0xff)
            return false;
    }
    return true;
}

int logstore_newest(const struct logstoreRing *ring)
{
    int best = -1;

    for (unsigned i = 0; i < LOGSTORE_SECTORS; i++) {
        if (ring->valid[i] && (best < 0 || ring->seq[i] > ring->seq[best]))
            best = (int)i;
    }
    return best;
}

uint8_t logstore_nextIndex(const struct logstoreRing *ring)
{
    int n = logstore_newest(ring);

    return (n < 0) ? 0 : (uint8_t)((n + 1) % LOGSTORE_SECTORS);
}

unsigned logstore_order(const struct logstoreRing *ring, uint8_t *order)
{
    unsigned count = 0;

    for (unsigned i = 0; i < LOGSTORE_SECTORS; i++) {
        if (!ring->valid[i])
            continue;
        /* Insertion by sequence number */
        unsigned j = count++;
        while (j > 0 && ring->seq[order[j - 1]] > ring->seq[i]) {
            order[j] = order[j - 1];
            j--;
        }
        order[j] = (uint8_t)i;
    }
    return count;
}

bool logstore_canContinue(const uint8_t *text, uint32_t used)
{
    uint32_t end = LOGSTORE_HDR + used;
    uint32_t max = LOGSTORE_SECTOR - LOGSTORE_HDR;

    if (used > max || end % 4 != 0
        || LOGSTORE_SECTOR - end < LOGSTORE_MIN_ROOM)
        return false;
    return logstore_blank(text + used, max - used);
}

uint32_t logstore_lastBoot(const char *text, uint32_t len, uint32_t hdrBoot)
{
    const size_t tag = strlen(LOGSTORE_SESSION);
    uint32_t boot = hdrBoot;

    for (uint32_t i = 0; i + tag < len; i++) {
        if ((i == 0 || text[i - 1] == '\n')
            && memcmp(text + i, LOGSTORE_SESSION, tag) == 0) {
            uint32_t v = 0;
            uint32_t j = i + (uint32_t)tag;
            while (j < len && text[j] >= '0' && text[j] <= '9')
                v = v * 10 + (uint32_t)(text[j++] - '0');
            if (j > i + tag)
                boot = v;
        }
    }
    return boot;
}

bool logstore_keepLine(const char *line, size_t len)
{
    static const char skip[] = " 1s:";
    const size_t n = sizeof(skip) - 1;

    for (size_t i = 0; i + n <= len; i++) {
        if (memcmp(line + i, skip, n) == 0)
            return false;
    }
    return true;
}
