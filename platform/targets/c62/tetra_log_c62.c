/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * TETRA log (openrtx/include/protocols/TETRA/TetraLog.h) on the C62: the
 * history ring in PSRAM, and a sender thread writing the lines to the
 * console UART, the TX line of the Kenwood connector, at the console baud
 * rate (115200).
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/sys/sys_io.h>
#include "protocols/TETRA/TetraLog.h"
#ifdef C62_PCLINK
#include "pclink_c62.h"
#endif
#ifdef CONFIG_LOG_STORE
#include "drivers/NVM/log_store_c62.h"
#endif

#ifndef C62_TETRA_LOG_HISTORY
#define C62_TETRA_LOG_HISTORY (256 * 1024)
#endif

#define CONSOLE_NODE DT_CHOSEN(zephyr_console)

/*
 * The vendor UART driver waits for each byte to leave the shift register
 * (87 us at 115200 baud) before taking the next: about 5 kB/s at best, not
 * enough for the PC link. So the TX FIFO is filled directly, as the
 * baseband dump does, then the thread sleeps for about half the time it
 * takes to empty. Some of the FIFO is left for the DSP, which writes its own
 * debug text to the same UART.
 */
#define UART_BASE DT_REG_ADDR(CONSOLE_NODE)
#define UART_THR 0x00
#define UART_TFL 0x80 /* TX FIFO level */
#define FIFO_FILL 24
#define FIFO_SLEEP_US 1400
#define CHUNK 32
#ifdef C62_PCLINK
/* The PC link's audio comes every 20 ms */
#define IDLE_SLEEP_MS 10
/* Room for the PC link's status text (vsnprintf) */
#define SENDER_STACK_SIZE 2048
#else
#define IDLE_SLEEP_MS 20
#define SENDER_STACK_SIZE 1024
#endif

static char history[C62_TETRA_LOG_HISTORY]
    __attribute__((section(".psram_section")));

static struct k_thread sender;
K_THREAD_STACK_DEFINE(sender_stack, SENDER_STACK_SIZE);

static void sender_main(void *p1, void *p2, void *p3)
{
    uint8_t buf[CHUNK];
    size_t len = 0, pos = 0;
#ifdef C62_PCLINK_DEBUG
    bool logMidLine = false, debugMidLine = false;
#endif

    (void)p1;
    (void)p2;
    (void)p3;

    for (;;) {
        if (pos == len) {
            pos = 0;
            len = 0;
#ifdef C62_PCLINK
            /* The PC link's packets first, whole, between log chunks */
            len = pclink_next(buf, sizeof(buf));
#ifdef C62_PCLINK_DEBUG
            /* Whole lines of each: neither cuts into the other's */
            if (len == 0 && !logMidLine) {
                len = pclink_debugNext(buf, sizeof(buf));
                if (len != 0)
                    debugMidLine = buf[len - 1] != '\n';
            }
            if (len == 0 && !debugMidLine) {
                len = tetraLog_next((char *)buf, sizeof(buf));
                if (len != 0)
                    logMidLine = buf[len - 1] != '\n';
            }
#else
            if (len == 0)
                len = tetraLog_next((char *)buf, sizeof(buf));
#endif
#else
            len = tetraLog_next((char *)buf, sizeof(buf));
#endif
            if (len == 0) {
                k_msleep(IDLE_SLEEP_MS);
                continue;
            }
        }
        uint32_t level = sys_read32(UART_BASE + UART_TFL);
        uint32_t room = (level < FIFO_FILL) ? FIFO_FILL - level : 0;
        for (; room > 0 && pos < len; room--)
            sys_write32(buf[pos++], UART_BASE + UART_THR);
        k_usleep(FIFO_SLEEP_US);
    }
}

/**
 * Start the TETRA log: call once at boot, before the receiver runs.
 */
void c62_tetraLogInit(void)
{
    tetraLog_init(history, sizeof(history));
    tetraLog_printf(k_uptime_get(),
                    "TETRA log, %u kB kept, side key + 0 "
                    "sends them",
                    (unsigned)(sizeof(history) / 1024));
#ifdef CONFIG_LOG_STORE
    logStore_init();
#endif

    /*
     * Above the OpenRTX threads (pthreads, all at the lowest priority,
     * without time slicing): at their level, an M17 transmission, Codec2
     * encoding all the time, left it no turn, and the PC link went quiet
     * until the end. Above the DMR/NXDN speech decoder (lowest - 1) and the
     * receivers (lowest - 2) too: the decoder left it no turn during speech
     * ("waiting for radio" on the page). It takes little: a few bytes every
     * 1.4 ms.
     */
    k_thread_create(&sender, sender_stack, K_THREAD_STACK_SIZEOF(sender_stack),
                    sender_main, NULL, NULL, NULL,
                    K_LOWEST_APPLICATION_THREAD_PRIO - 3, 0, K_NO_WAIT);
    k_thread_name_set(&sender, "tetralog");
}
