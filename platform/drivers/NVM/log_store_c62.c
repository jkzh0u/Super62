/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * TETRA log kept in flash over a power off. The partition is a ring of 16
 * sectors (core/logstore.h): each has a header with its sequence number,
 * then the log text, appended in words as it comes. At power on the newest
 * sector is continued, or the next one erased, and a "--- session, boot N
 * ---" line starts the session. Side key + 0 (and the PC link's "log")
 * send the sessions before this one, then the history in RAM.
 *
 * The firmware runs in place from the same flash, which stalls while it is
 * erased or written. So the work is small and done in one thread, above
 * the OpenRTX threads, once a second at most:
 *   - lines are copied from the history ring to a 4 kB image of the sector
 *     (not written yet), not while the PTT is held;
 *   - every COMMIT_MS the new words are programmed, one 256-byte page at a
 *     time with a pause after each (a page: about a millisecond);
 *   - a full sector is closed and the next one erased (a few tens of
 *     milliseconds, then a pause as in the call store), once per 4 kB.
 * logStore_flush() writes the rest when the power knob is turned off.
 */

#include <stdio.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/storage/flash_map.h>
#include "core/logstore.h"
#include "interfaces/platform.h"
#include "protocols/TETRA/TetraLog.h"
#include "flash_guard_c62.h"
#include "log_store_c62.h"

#define PART_BASE FIXED_PARTITION_OFFSET(log_store_partition)
#define PART_DEV FIXED_PARTITION_DEVICE(log_store_partition)

BUILD_ASSERT(FIXED_PARTITION_SIZE(log_store_partition)
                 == LOGSTORE_SECTOR * LOGSTORE_SECTORS,
             "log store partition size");
BUILD_ASSERT(FIXED_PARTITION_OFFSET(log_store_partition)
                     + FIXED_PARTITION_SIZE(log_store_partition)
                 <= C62_FLASH_WRITE_END,
             "log store reaches the factory data");

/* At most this much log is lost if the power goes without warning */
#define COMMIT_MS 30000
#define POLL_MS 1000
#define PAGE 256u
#define LINES_MAX 512u

static K_MUTEX_DEFINE(lock);
static const struct device *dev = PART_DEV;

/* Image of the sector being written; bytes before flushed are in flash */
static uint8_t stage[LOGSTORE_SECTOR]
    __attribute__((section(".psram_section")));
static struct logstoreRing ring;
static int cur = -1;
static uint32_t curSeq;
static uint32_t fill;
static uint32_t flushed;
static uint32_t boot;
static uint32_t ringPos;
static bool ready;
static int64_t lastCommit;

/* Where this session starts: sequence number of the sector, offset in text */
static uint32_t sessSeq;
static uint32_t sessOff;

/* Previous sessions being sent */
static uint8_t sendOrder[LOGSTORE_SECTORS];
static uint32_t sendLen[LOGSTORE_SECTORS];
static unsigned sendCount;
static unsigned sendIdx;
static uint32_t sendOff;

static struct k_thread thread;
K_THREAD_STACK_DEFINE(thread_stack, 2560);

static off_t secAddr(unsigned i)
{
    return PART_BASE + (off_t)i * LOGSTORE_SECTOR;
}

/** Program bytes a page at a time, with a pause after each */
static int program(off_t addr, const uint8_t *data, uint32_t len, bool pause)
{
    while (len > 0) {
        uint32_t n = PAGE - (uint32_t)(addr % PAGE);
        if (n > len)
            n = len;
        int ret = flash_write(dev, addr, data, n);
        if (ret < 0)
            return ret;
        addr += n;
        data += n;
        len -= n;
        if (pause)
            k_msleep(2);
    }
    return 0;
}

/** Program the words not yet in flash. Lock held. */
static void commit(bool final, bool pause)
{
    if (cur < 0 || fill <= LOGSTORE_HDR)
        return;
    if (final) {
        /* Pad to a word with empty lines */
        while (fill % 4 != 0)
            stage[fill++] = '\n';
    }
    uint32_t end = fill & ~3u;
    if (end <= flushed)
        return;
    if (program(secAddr((unsigned)cur) + flushed, stage + flushed,
                end - flushed, pause) == 0)
        flushed = end;
}

/** Start the next sector. Lock held. */
static void newSector(bool pause)
{
    unsigned idx = logstore_nextIndex(&ring);
    uint8_t probe[PAGE];
    bool blank = true;

    for (uint32_t off = 0; blank && off < LOGSTORE_SECTOR; off += PAGE) {
        if (flash_read(dev, secAddr(idx) + off, probe, PAGE) < 0
            || !logstore_blank(probe, PAGE))
            blank = false;
    }
    if (!blank) {
        uint32_t c = k_cycle_get_32();
        flash_erase(dev, secAddr(idx), LOGSTORE_SECTOR);
        uint32_t us = (uint32_t)k_cyc_to_us_floor64(k_cycle_get_32() - c);
        if (pause)
            k_msleep(20);
        tetraLog_printf(k_uptime_get(), "log store: sector %u erased, %u us",
                        idx, us);
    }

    curSeq++;
    memset(stage, 0xff, sizeof(stage));
    logstore_hdrEncode(stage, curSeq, boot);
    cur = (int)idx;
    ring.valid[idx] = true;
    ring.seq[idx] = curSeq;
    ring.boot[idx] = boot;
    fill = LOGSTORE_HDR;
    flushed = 0;
}

/** Add whole lines to the image. Lock held. */
static void append(const char *s, uint32_t n, bool pause)
{
    while (n > 0) {
        const char *nl = memchr(s, '\n', n);
        uint32_t len = (nl != NULL) ? (uint32_t)(nl - s) + 1 : n;
        if (logstore_keepLine(s, len)) {
            if (fill + len > LOGSTORE_SECTOR) {
                /* Close this sector, the line goes in the next */
                commit(true, pause);
                newSector(pause);
            }
            memcpy(stage + fill, s, len);
            fill += len;
        }
        s += len;
        n -= len;
    }
}

/** Copy the new lines from the history ring. Lock held. */
static void pull(bool pause)
{
    char buf[LINES_MAX];

    for (int i = 0; i < 64; i++) {
        size_t n = tetraLog_readFrom(&ringPos, buf, sizeof(buf));
        if (n == 0)
            break;
        append(buf, (uint32_t)n, pause);
    }
}

static void thread_main(void *p1, void *p2, void *p3)
{
    (void)p1;
    (void)p2;
    (void)p3;

    for (;;) {
        k_msleep(POLL_MS);
        /* No flash work while transmitting */
        if (platform_getPttStatus())
            continue;
        k_mutex_lock(&lock, K_FOREVER);
        pull(true);
        int64_t now = k_uptime_get();
        if (now - lastCommit >= COMMIT_MS) {
            commit(false, true);
            lastCommit = now;
        }
        k_mutex_unlock(&lock);
    }
}

/** Sessions before this one: sizes, oldest sector first. Lock held. */
static uint32_t prevBegin(void)
{
    uint32_t total = 0;

    k_mutex_lock(&lock, K_FOREVER);
    unsigned n = logstore_order(&ring, sendOrder);
    sendCount = 0;
    for (unsigned i = 0; i < n; i++) {
        unsigned idx = sendOrder[i];
        uint32_t len;
        if (ring.seq[idx] > sessSeq)
            break;
        if (ring.seq[idx] == sessSeq) {
            len = sessOff;
        } else {
            len = 0;
            uint8_t b[64];
            bool end = false;
            while (!end && len < LOGSTORE_SECTOR - LOGSTORE_HDR) {
                if (flash_read(dev, secAddr(idx) + LOGSTORE_HDR + len, b,
                               sizeof(b)) < 0)
                    break;
                uint32_t u = logstore_used(b, sizeof(b));
                len += u;
                end = u < sizeof(b);
            }
        }
        if (len > 0) {
            sendOrder[sendCount] = (uint8_t)idx;
            sendLen[sendCount++] = len;
            total += len;
        }
    }
    sendIdx = 0;
    sendOff = 0;
    k_mutex_unlock(&lock);
    return total;
}

static size_t prevReadNext(char *buf, size_t len)
{
    while (sendIdx < sendCount) {
        uint32_t left = sendLen[sendIdx] - sendOff;
        if (left == 0) {
            sendIdx++;
            sendOff = 0;
            continue;
        }
        uint32_t n = (left < len) ? left : (uint32_t)len;
        k_mutex_lock(&lock, K_FOREVER);
        int ret = flash_read(dev, secAddr(sendOrder[sendIdx]) + LOGSTORE_HDR
                             + sendOff, buf, n);
        k_mutex_unlock(&lock);
        if (ret < 0) {
            sendIdx = sendCount;
            return 0;
        }
        /* A torn or erased byte must not look like the PC link's data */
        for (uint32_t i = 0; i < n; i++) {
            uint8_t c = (uint8_t)buf[i];
            if (c == 0xff) {
                n = i;
                sendLen[sendIdx] = sendOff + i;
                break;
            }
            if (c != '\n' && c != '\t' && (c < 0x20 || c > 0x7e))
                buf[i] = '?';
        }
        sendOff += n;
        if (n > 0)
            return n;
    }
    return 0;
}

void logStore_init(void)
{
    uint8_t hdr[LOGSTORE_HDR];
    uint32_t hdrBoot = 0;

    if (!device_is_ready(dev))
        return;

    memset(&ring, 0, sizeof(ring));
    for (unsigned i = 0; i < LOGSTORE_SECTORS; i++) {
        if (flash_read(dev, secAddr(i), hdr, sizeof(hdr)) == 0)
            ring.valid[i] = logstore_hdrDecode(hdr, &ring.seq[i],
                                               &ring.boot[i]);
    }

    k_mutex_lock(&lock, K_FOREVER);
    boot = 1;
    int newest = logstore_newest(&ring);
    bool carryOn = false;
    if (newest >= 0) {
        curSeq = ring.seq[newest];
        hdrBoot = ring.boot[newest];
        if (flash_read(dev, secAddr((unsigned)newest), stage,
                       LOGSTORE_SECTOR) == 0) {
            uint32_t used = logstore_used(stage + LOGSTORE_HDR,
                                          LOGSTORE_SECTOR - LOGSTORE_HDR);
            boot = logstore_lastBoot((const char *)stage + LOGSTORE_HDR, used,
                                     hdrBoot) + 1;
            if (logstore_canContinue(stage + LOGSTORE_HDR, used)) {
                carryOn = true;
                cur = newest;
                fill = flushed = LOGSTORE_HDR + used;
                sessSeq = curSeq;
                sessOff = used;
            }
        }
    }
    if (!carryOn) {
        newSector(false);
        sessSeq = curSeq;
        sessOff = 0;
    }

    char line[48];
    int n = snprintf(line, sizeof(line), LOGSTORE_SESSION "%lu ---\n",
                     (unsigned long)boot);
    append(line, (uint32_t)n, false);
    ready = true;
    lastCommit = k_uptime_get();
    k_mutex_unlock(&lock);

    tetraLog_setPrevious(prevBegin, prevReadNext);
    tetraLog_printf(k_uptime_get(),
                    "log store: boot %lu, sector %d seq %lu, %s",
                    (unsigned long)boot, cur, (unsigned long)curSeq,
                    carryOn ? "continued" : "new sector");

    k_thread_create(&thread, thread_stack, K_THREAD_STACK_SIZEOF(thread_stack),
                    thread_main, NULL, NULL, NULL,
                    K_LOWEST_APPLICATION_THREAD_PRIO - 1, 0, K_NO_WAIT);
    k_thread_name_set(&thread, "logstore");
}

void logStore_flush(void)
{
    if (!ready || k_mutex_lock(&lock, K_MSEC(200)) != 0)
        return;
    pull(false);
    commit(true, false);
    k_mutex_unlock(&lock);
}
