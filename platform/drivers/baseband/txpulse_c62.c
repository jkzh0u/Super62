/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include <zephyr/kernel.h>
#include <interfaces/radio.h>
#include <interfaces/tx_pulse.h>
#include "../audio/csk6_codec.h"

/*
 * Pulsed transmit: a thread above the audio worker (priority 5) and the rtx
 * thread waits for each switch's time (asleep until about a millisecond
 * before it, then on the cycle counter) and does the switch, a bus
 * transaction of the BK4819 (radio_txPa). No pthread mutex or thread, so
 * the pthread limits (zephyr.conf) are not touched.
 */
#define PULSE_PRIORITY 2
#define PULSE_STACK 2048
#ifdef CONFIG_DMR_TX_RAMP
#define QUEUE_LEN DMR_PULSE_MAX_EVENTS
#else
#define QUEUE_LEN 8
#endif
/* Asleep until this long before the time, us; the rest is a busy wait */
#define SPIN_US 800
/* A switch this much past its time is not done: the carrier would be wrong */
#define STALE_US 20000
/* A boundary older than this is not trusted, us */
#define BOUNDARY_MAX_AGE_US 100000

struct event {
    uint32_t cyc;  /* When to switch */
    uint32_t base; /* The boundary it was set from, for the statistics */
    uint32_t gen;  /* The call it belongs to */
    uint8_t kind;  /* enum dmrPulseKind */
    uint8_t level; /* For DMR_PULSE_BIAS */
};

static K_THREAD_STACK_DEFINE(stack, PULSE_STACK);
static struct k_thread thread;
static bool started;
K_MSGQ_DEFINE(queue, sizeof(struct event), QUEUE_LEN, 4);
static K_MUTEX_DEFINE(switchLock);
static volatile uint32_t generation;
static volatile bool running;
static struct dmrPulseStats stats;

static int64_t usToCyc(int64_t us)
{
    return us * (int64_t)sys_clock_hw_cycles_per_sec() / 1000000;
}

static int64_t cycToUs(int64_t cyc)
{
    return cyc * 1000000 / (int64_t)sys_clock_hw_cycles_per_sec();
}

static void pulseThread(void *a, void *b, void *c)
{
    (void)a;
    (void)b;
    (void)c;
    struct event ev;
    for (;;) {
        k_msgq_get(&queue, &ev, K_FOREVER);
        if (ev.gen != generation)
            continue;
        int32_t rem = (int32_t)(ev.cyc - k_cycle_get_32());
        if (cycToUs(rem) > 2 * SPIN_US)
            k_sleep(K_USEC(cycToUs(rem) - SPIN_US));
        while ((int32_t)(ev.cyc - k_cycle_get_32()) > 0)
            ;
        k_mutex_lock(&switchLock, K_FOREVER);
        if (running && ev.gen == generation) {
            uint32_t t0 = k_cycle_get_32();
            int64_t late = cycToUs((int32_t)(t0 - ev.cyc));
            if (late > STALE_US) {
                stats.dropped++;
            } else {
#ifdef CONFIG_DMR_TX_RAMP
                if (ev.kind == DMR_PULSE_BIAS) {
                    radio_txPaBias(ev.level);
                    uint32_t t1 = k_cycle_get_32();
                    dmrPulseStats_addBias(&stats,
                                          late > 0 ? (uint32_t)late : 0,
                                          (uint32_t)cycToUs((int32_t)(t1 - t0)));
                } else
#endif
                {
                    bool on = (ev.kind == DMR_PULSE_PA_ON);
                    radio_txPa(on);
                    uint32_t t1 = k_cycle_get_32();
                    dmrPulseStats_add(&stats, on,
                                      (int32_t)cycToUs((int32_t)(t0 - ev.base)),
                                      late > 0 ? (uint32_t)late : 0,
                                      (uint32_t)cycToUs((int32_t)(t1 - t0)));
                }
            }
        }
        k_mutex_unlock(&switchLock);
    }
}

void txPulse_open(void)
{
    if (!started) {
        k_thread_create(&thread, stack, K_THREAD_STACK_SIZEOF(stack),
                        pulseThread, NULL, NULL, NULL,
                        K_PRIO_PREEMPT(PULSE_PRIORITY), 0, K_NO_WAIT);
        k_thread_name_set(&thread, "txpulse");
        started = true;
    }
    k_mutex_lock(&switchLock, K_FOREVER);
    generation++;
    k_msgq_purge(&queue);
    dmrPulseStats_reset(&stats);
    running = true;
    k_mutex_unlock(&switchLock);
}

void txPulse_close(void)
{
    /* The lock waits for a switch in hand: none after this returns */
    k_mutex_lock(&switchLock, K_FOREVER);
    running = false;
    generation++;
    k_msgq_purge(&queue);
#ifdef CONFIG_DMR_TX_RAMP
    radio_txPaBias(RADIO_PA_BIAS_FULL);
#endif
    k_mutex_unlock(&switchLock);
}

static bool put(uint32_t base, int32_t delayUs, const struct dmrPulseEvent *e)
{
    struct event ev = {
        .cyc = base + (uint32_t)(int32_t)usToCyc((int64_t)delayUs + e->us),
        .base = base,
        .gen = generation,
        .kind = e->kind,
        .level = e->level,
    };
    if (k_msgq_put(&queue, &ev, K_NO_WAIT) != 0) {
        stats.dropped++;
        return false;
    }
    return true;
}

bool txPulse_schedule(const struct dmrPulseTimes *t)
{
    uint32_t base;
    int32_t delay;
    if (!running || !csk6codec_txBoundary(&base, &delay))
        return false;
    if (cycToUs((int32_t)(k_cycle_get_32() - base)) > BOUNDARY_MAX_AGE_US)
        return false;
    struct dmrPulseEvent ev[DMR_PULSE_MAX_EVENTS];
#ifdef CONFIG_DMR_TX_RAMP
    unsigned n = dmrPulse_events(ev, t, C62_DMR_TX_RAMP_US,
                                 C62_DMR_TX_RAMP_STEPS,
                                 C62_DMR_TX_PULSE_GUARD_US,
                                 RADIO_PA_BIAS_FULL);
#else
    unsigned n = dmrPulse_events(ev, t, 0, 0, 0, 0);
#endif
    bool ok = true;
    for (unsigned i = 0; i < n; i++)
        ok = put(base, delay, &ev[i]) && ok;
    return ok;
}

int32_t txPulse_latencyUs(void)
{
    return csk6codec_txLatencyUs();
}

void txPulse_stats(struct dmrPulseStats *s)
{
    k_mutex_lock(&switchLock, K_FOREVER);
    *s = stats;
    k_mutex_unlock(&switchLock);
}
