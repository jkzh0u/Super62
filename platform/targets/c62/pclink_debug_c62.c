/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Debug console on the PC link (C62_PCLINK_DEBUG): "@d <command>" lines
 * from the computer, carried out by the command thread (pclink_cmd_c62.c),
 * answered with log lines starting "dbg ". The log, the PC link and the PTT
 * keep working, unlike the C62_REMOTE builds. See "@d help" for the
 * commands, and scripts/c62_console.py for a prompt on the computer.
 *
 * The replies have their own queue, written by the command thread only and
 * read by the log sender only (tetra_log_c62.c), as the log's own queue is
 * written by the rtx thread. A reply waits for room in it rather than
 * losing lines: a thread list or a register dump is longer than it.
 *
 * The thread list needs the Kconfig options of
 * platform/mcu/CSK6011B/debug.conf, which the build adds with this option.
 */

#include <malloc.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <hwconfig.h>
#include "core/state.h"
#include "core/ui.h"
#include "core/event.h"
#include "rtx/rtx.h"
#include "drivers/baseband/BK4819.h"
#include "protocols/TETRA/TetraLog.h"
#ifdef CONFIG_TETRA
#include "protocols/TETRA/TetraDemod.h"
#include "protocols/TETRA/TetraStatus.h"
#ifdef CONFIG_TETRA_SPEECH
#include "protocols/TETRA/TetraSpeech.h"
#endif
#endif
#ifdef CONFIG_DMR_RX
#include "protocols/DMR/DmrStatus.h"
#endif
#ifdef CONFIG_NXDN_RX
#include "protocols/NXDN/NxdnStatus.h"
#endif
#ifdef CONFIG_P25_RX
#include "protocols/P25/P25Status.h"
#endif
#include "pclink_c62.h"

/* threads.c: configure the rtx thread again (as C62_REMOTE does) */
volatile bool ui_rtxSyncRequest;

/* Replies: a power of two */
#define OUT_SIZE 2048
#define DBG_LINE_MAX 140
/* How long a reply waits for room before its line is dropped */
#define OUT_WAIT_MS 2000
/* Fastest automatic status */
#define AUTO_MIN_MS 200

static char out[OUT_SIZE];
static volatile uint32_t outHead; /* Written by the command thread */
static volatile uint32_t outTail; /* Written by the log sender */
static uint32_t outDropped;

static uint32_t autoMs;
static int64_t autoNext;

/* The mode letters of the status, by OPMODE_ value (as the PC link's) */
static const char modeLetters[] = "?FDMTNP";

/* Big structures, read by this thread only: not on its 2 kB stack */
static union {
#ifdef CONFIG_TETRA
    struct {
        struct tetraStatus ts;
        struct tetraDiag dg;
    } t;
#endif
#ifdef CONFIG_DMR_RX
    struct dmrStatus dmr;
#endif
#ifdef CONFIG_NXDN_RX
    struct nxdnStatus nxdn;
#endif
#ifdef CONFIG_P25_RX
    struct p25Status p25;
#endif
    char none;
} big;

static void reply(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static void reply(const char *fmt, ...)
{
    static char line[DBG_LINE_MAX];
    int64_t now = k_uptime_get();
    int n = snprintf(line, sizeof(line), "%6lu.%03u  dbg ",
                     (unsigned long)(now / 1000), (unsigned)(now % 1000));
    va_list ap;
    va_start(ap, fmt);
    int m = vsnprintf(line + n, sizeof(line) - n - 1, fmt, ap);
    va_end(ap);
    if (m < 0)
        return;
    n += m;
    if (n > (int)sizeof(line) - 2)
        n = sizeof(line) - 2;
    line[n++] = '\n';

    int64_t until = k_uptime_get() + OUT_WAIT_MS;
    while (OUT_SIZE - (outHead - outTail) < (uint32_t)n) {
        if (k_uptime_get() > until) {
            outDropped++;
            return;
        }
        k_msleep(10);
    }
    uint32_t head = outHead;
    for (int i = 0; i < n; i++)
        out[(head + i) % OUT_SIZE] = line[i];
    compiler_barrier();
    outHead = head + n;
}

size_t pclink_debugNext(uint8_t *buf, size_t len)
{
    uint32_t tail = outTail;
    uint32_t avail = outHead - tail;
    compiler_barrier();
    if (avail > len)
        avail = len;
    for (uint32_t i = 0; i < avail; i++)
        buf[i] = (uint8_t)out[(tail + i) % OUT_SIZE];
    compiler_barrier();
    outTail = tail + avail;
    return avail;
}

/* Hz as MHz with 5 decimals, newlib's printf has no %f in use here */
#define DBG_MHZ(hz) \
    (unsigned long)((hz) / 1000000), (unsigned long)((hz) % 1000000 / 10)

static void help(void)
{
    reply("commands (@d ...):");
    reply(" s              status; a <ms>: every <ms>, 0 off");
    reply(" f <hz>         tune; fo [hz]: fine RX offset; v <0-15>: volume");
    reply(" rr <reg>, rw <reg> <val>, regs: BK4819 registers");
    reply(" th             threads: CPU %% since the last th, stack, prio");
    reply(" mem            heaps");
#ifdef CONFIG_TETRA
    reply(" t, cells, dm   TETRA receiver, cells measured, direct mode");
    reply(" search, skip   TETRA cell search, stop the call");
    reply(" r [0|1]        restart the TETRA receiver; afc [0|1]");
    reply(" afcset <hz>    TETRA correction, live and stored");
    reply(" rxg [0-63]     TETRA BK4819 RX gain 2, 63 = 0 dB (not kept)");
    reply(" p [name [val]] TETRA demodulator parameters");
#endif
#if defined(CONFIG_DMR_RX) || defined(CONFIG_NXDN_RX) || defined(CONFIG_P25_RX)
    reply(" dmr, nxdn, p25 receiver status");
#endif
    reply(" log            send the stored log");
    reply("also @m <%s>, @k <keys> [l], @s <key> <val>, @g, @v",
          modeLetters + 1);
}

static void status(void)
{
    pthread_mutex_lock(&state_mutex);
    uint8_t mode = state.channel.mode;
    uint32_t rx = state.channel.rx_frequency;
    uint8_t volume = state.volume;
    pthread_mutex_unlock(&state_mutex);

    reply("s up=%lus mode=%c f=%lu.%05lu rssi=%ld fo=%ld vol=%u saves=%lu "
          "cmds=%lu",
          (unsigned long)(k_uptime_get() / 1000),
          mode < sizeof(modeLetters) - 1 ? modeLetters[mode] : '?', DBG_MHZ(rx),
          (long)rtx_getRssi(), (long)c62_getRxOffset(), volume / 17,
          (unsigned long)state_nvmSaves, (unsigned long)pclink_commandCount());

#ifdef CONFIG_TETRA
    if (mode == OPMODE_TETRA) {
        struct tetraStatus *ts = &big.t.ts;
        struct tetraDiag *dg = &big.t.dg;
        tetra_getStatus(ts);
        tetra_getDiag(dg);
        reply("  sync=%d lk=%d err=%u%% cfo=%d clk=%dppm crc=%lu cell=%u-%u "
              "la=%u call=%d dst=%lu talker=%lu follow=%lu",
              ts->sync, dg->locked, dg->phaseErr, dg->carrierHz, dg->clockPpm,
              (unsigned long)dg->crcOk, ts->mcc, ts->mnc, ts->la, ts->call,
              (unsigned long)ts->callDst, (unsigned long)ts->talker,
              (unsigned long)ts->followHz);
    }
#endif
}

#ifdef CONFIG_TETRA
static void tetraDetail(void)
{
    struct tetraStatus *ts = &big.t.ts;
    struct tetraDiag *dg = &big.t.dg;
    tetra_getStatus(ts);
    tetra_getDiag(dg);
    reply("t sync=%d dmo=%d lk=%d err=%u%% cfo=%dHz clk=%dppm sym=%lu",
          ts->sync, ts->dmo, dg->locked, dg->phaseErr, dg->carrierHz,
          dg->clockPpm, (unsigned long)dg->symbols);
    reply("  crc=%lu realign=%lu reacq=%lu slips=%lu resync=%u overrun=%u "
          "worst=%lums",
          (unsigned long)dg->crcOk, (unsigned long)dg->realigned,
          (unsigned long)dg->reacquired, (unsigned long)dg->slips, ts->resyncs,
          ts->overruns, (unsigned long)dg->updateMax);
    reply("  tuned=%lu.%05lu main=%lu.%05lu cell=%u-%u cc=%u la=%u load=%u "
          "enc=%d searching=%d roam=%u",
          DBG_MHZ(ts->tunedHz), DBG_MHZ(ts->dlFreq), ts->mcc, ts->mnc,
          ts->colourCode, ts->la, ts->load, ts->airEncryption, ts->searching,
          ts->roamState);
    reply("  call=%d id=%u group=%d enc=%d voice=%d dst=%lu talker=%lu "
          "follow=%lu",
          ts->call, ts->callId, ts->callGroup, ts->callEncrypted, ts->voice,
          (unsigned long)ts->callDst, (unsigned long)ts->talker,
          (unsigned long)ts->followHz);
    reply("  eq seed=%d taps(x1000) %d %d %d %d %d %d %d %d %d", dg->eqSeed,
          (int)(1000 * dg->eq[0]), (int)(1000 * dg->eq[1]),
          (int)(1000 * dg->eq[2]), (int)(1000 * dg->eq[3]),
          (int)(1000 * dg->eq[4]), (int)(1000 * dg->eq[5]),
          (int)(1000 * dg->eq[6]), (int)(1000 * dg->eq[7]),
          (int)(1000 * dg->eq[8]));
#ifdef CONFIG_TETRA_SPEECH
    uint32_t frames, bad, otherTs;
    uint32_t played, busy, noStream, noBuffer, bursts, streams;
    tetraSpeech_stats(&frames, &bad, &otherTs);
    tetraSpeech_playStats(&played, &busy, &noStream, &noBuffer, &bursts,
                          &streams);
    reply("  speech frames=%lu bad=%lu otherTs=%lu played=%lu busy=%lu "
          "nostream=%lu nobuf=%lu",
          (unsigned long)frames, (unsigned long)bad, (unsigned long)otherTs,
          (unsigned long)played, (unsigned long)busy, (unsigned long)noStream,
          (unsigned long)noBuffer);
#endif
#ifdef CONFIG_TETRA_AFC
    reply("  afc=%d stored=%dHz", !state.settings.tetraAfcOff,
          (int)state.settings.tetraAfcOffset);
#endif
}

static void tetraCells(void)
{
    struct tetraStatus *ts = &big.t.ts;
    tetra_getStatus(ts);
    reply("cells serving %lu.%05lu la=%u, %u neighbours:", DBG_MHZ(ts->dlFreq),
          ts->la, ts->nNeighbours);
    for (unsigned i = 0; i < ts->nNeighbours && i < TETRA_STATUS_NEIGHBOURS;
         i++) {
        const struct tetraStatusNeighbour *nb = &ts->neighbour[i];
        reply("  nb %lu.%05lu carrier=%u la=%u load=%u%s", DBG_MHZ(nb->freq),
              nb->carrier, nb->la, nb->load, nb->other ? " other" : "");
    }
    if (ts->nMeasured == 0) {
        reply("  nothing measured yet");
        return;
    }
    reply("  measured %lus ago, strongest first:",
          (unsigned long)((k_uptime_get() - ts->measuredTime) / 1000));
    for (unsigned i = 0; i < ts->nMeasured && i < TETRA_STATUS_MEASURED; i++)
        reply("  %lu.%05lu %d dBm", DBG_MHZ(ts->measured[i].freq),
              ts->measured[i].rssi);
}

static void tetraDmo(void)
{
    struct tetraStatus *ts = &big.t.ts;
    struct tetraDiag *dg = &big.t.dg;
    tetra_getStatus(ts);
    tetra_getDiag(dg);
    reply("dm lk=%d sync=%d dmo=%d err=%u%% cfo=%d bursts=%lu ok=%lu "
          "via=%u-%u call=%d talker=%lu dst=%lu",
          dg->dmoLocked, ts->sync, ts->dmo, dg->phaseErr, dg->carrierHz,
          (unsigned long)dg->dmoBursts, (unsigned long)dg->dmoGood, ts->relay,
          ts->relayAddr, ts->call, (unsigned long)ts->talker,
          (unsigned long)ts->callDst);
}

static float *param(const char *name)
{
    static const struct {
        const char *name;
        size_t offset;
    } params[] = {
#define P(n)                                     \
    {                                            \
        #n, offsetof(struct tetraDemodParams, n) \
    }
        P(costAlpha), P(timingKp),  P(timingKi), P(fitAlpha),
        P(eqMu),      P(softScale), P(eqBiasMu), P(fitHold),
        P(acqEnergy), P(okHold),    P(ctxMu),    P(ctxSpan),
#undef P
    };
    for (size_t i = 0; i < ARRAY_SIZE(params); i++) {
        if (name == NULL || !strcmp(name, params[i].name))
            return (float *)((char *)&tetraDemodParams + params[i].offset);
    }
    return NULL;
}

static void printParam(const char *name, float v)
{
    const char *sign = v < 0 ? "-" : "";
    if (v < 0)
        v = -v;
    reply("p %s %s%ld.%06ld", name, sign, (long)v,
          (long)((v - (long)v) * 1e6f));
}

static void params(int argc, char **argv)
{
    static const char *names[] = {
        "costAlpha", "timingKp", "timingKi",  "fitAlpha", "eqMu",  "softScale",
        "eqBiasMu",  "fitHold",  "acqEnergy", "okHold",   "ctxMu", "ctxSpan",
    };
    if (argc == 1) {
        for (size_t i = 0; i < ARRAY_SIZE(names); i++)
            printParam(names[i], *param(names[i]));
        return;
    }
    float *p = param(argv[1]);
    if (p == NULL) {
        reply("E p: no parameter %s", argv[1]);
        return;
    }
    if (argc >= 3)
        *p = strtof(argv[2], NULL);
    printParam(argv[1], *p);
}
#endif /* CONFIG_TETRA */

#ifdef CONFIG_DMR_RX
static void dmrStatus(void)
{
    struct dmrStatus *s = &big.dmr;
    dmr_getStatus(s);
    reply("dmr lk=%d sync=%d cc=%d err=%u%% inv=%d good=%lu bad=%lu "
          "tuned=%lu.%05lu ts1=%d ts2=%d recent=%u",
          s->locked, (int)s->sync, s->ccKnown ? s->colourCode : -1,
          s->symbolError, s->inverted, (unsigned long)s->goodBursts,
          (unsigned long)s->badBursts, DBG_MHZ(s->tunedHz), s->slot[1].active,
          s->slot[2].active, s->nRecent);
}
#endif

#ifdef CONFIG_NXDN_RX
static void nxdnStatus(void)
{
    struct nxdnStatus *s = &big.nxdn;
    nxdn_getStatus(s);
    reply("nxdn lk=%d ran=%d err=%u%% inv=%d good=%lu bad=%lu "
          "tuned=%lu.%05lu control=%d follow=%lu loc=%lu call=%d recent=%u",
          s->locked, s->ranKnown ? s->ran : -1, s->symbolError, s->inverted,
          (unsigned long)s->goodFrames, (unsigned long)s->badFrames,
          DBG_MHZ(s->tunedHz), s->control, (unsigned long)s->followHz,
          (unsigned long)s->location, s->current.active, s->nRecent);
}
#endif

#ifdef CONFIG_P25_RX
static void p25Status(void)
{
    struct p25Status *s = &big.p25;
    p25_getStatus(s);
    reply("p25 lk=%d nac=%03X err=%u%% inv=%d good=%lu bad=%lu "
          "tuned=%lu.%05lu call=%d recent=%u",
          s->locked, s->nacKnown ? s->nac : 0xfff, s->symbolError, s->inverted,
          (unsigned long)s->goodFrames, (unsigned long)s->badFrames,
          DBG_MHZ(s->tunedHz), s->current.active, s->nRecent);
    reply("  control=%d follow=%lu site=%d net=%d wacn=%05lX sys=%03X "
          "rfss=%u site=%u ph2=%d tdma=%d slot=%u",
          s->control, (unsigned long)s->followHz, s->siteKnown, s->netKnown,
          (unsigned long)s->wacn, s->sysid, s->rfss, s->site, s->tdmaSite,
          s->followTdma, s->followSlot);
}
#endif

static void regs(void)
{
    for (unsigned base = 0; base < 0x80; base += 8) {
        uint16_t v[8];
        for (unsigned i = 0; i < 8; i++)
            v[i] = BK4819_readReg(&c62_bk4819, base + i);
        reply("%02x: %04x %04x %04x %04x %04x %04x %04x %04x", base, v[0], v[1],
              v[2], v[3], v[4], v[5], v[6], v[7]);
    }
}

#ifdef CONFIG_THREAD_MONITOR
#define MAX_THREADS 32

static struct k_thread *threads[MAX_THREADS];
static unsigned nThreads;

/* Each thread's run time at the last "th", to give the CPU since */
static const struct k_thread *lastThread[MAX_THREADS];
static uint64_t lastCycles[MAX_THREADS];
static unsigned nLast;
static uint64_t nowCycles[MAX_THREADS];
static int64_t lastMs;

static void collect(const struct k_thread *t, void *user)
{
    (void)user;
    if (nThreads < MAX_THREADS)
        threads[nThreads++] = (struct k_thread *)t;
}

static uint64_t cyclesBefore(const struct k_thread *t)
{
    for (unsigned i = 0; i < nLast; i++)
        if (lastThread[i] == t)
            return lastCycles[i];
    return 0;
}

static void threadList(void)
{
    /* Unlocked: measuring the stacks takes a while, with interrupts on */
    nThreads = 0;
    k_thread_foreach_unlocked(collect, NULL);

    int64_t now = k_uptime_get();
    uint64_t span = (uint64_t)(now - lastMs)
                  * (sys_clock_hw_cycles_per_sec() / 1000);
    reply("th %u threads, CPU over the last %lu ms%s", nThreads,
          (unsigned long)(now - lastMs), lastMs == 0 ? " (since boot)" : "");
    reply("  %-14s %10s %4s %6s %13s", "name", "thread", "prio", "cpu",
          "stack used");

    for (unsigned i = 0; i < nThreads; i++) {
        struct k_thread *t = threads[i];
        const char *name = k_thread_name_get(t);
        if (name == NULL || name[0] == '\0')
            name = "-";

        unsigned permille = 0;
        nowCycles[i] = 0;
#ifdef CONFIG_THREAD_RUNTIME_STATS
        k_thread_runtime_stats_t rs;
        if (k_thread_runtime_stats_get(t, &rs) == 0) {
            nowCycles[i] = rs.execution_cycles;
            uint64_t used = rs.execution_cycles - cyclesBefore(t);
            if (span > 0)
                permille = (unsigned)(used * 1000 / span);
        }
#endif

        char stack[24];
#ifdef CONFIG_INIT_STACKS
        size_t unused = 0;
        if (k_thread_stack_space_get(t, &unused) == 0)
            snprintf(stack, sizeof(stack), "%u/%u",
                     (unsigned)(t->stack_info.size - unused),
                     (unsigned)t->stack_info.size);
        else
#endif
            snprintf(stack, sizeof(stack), "?/%u",
                     (unsigned)t->stack_info.size);
        reply("  %-14.14s %10p %4d %3u.%u%% %13s", name, (void *)t,
              k_thread_priority_get(t), permille / 10, permille % 10, stack);
    }

    for (unsigned i = 0; i < nThreads; i++) {
        lastThread[i] = threads[i];
        lastCycles[i] = nowCycles[i];
    }
    nLast = nThreads;
    lastMs = now;
}
#endif

static void memory(void)
{
    struct mallinfo mi = mallinfo();
    reply("mem malloc arena=%u used=%u free=%u", (unsigned)mi.arena,
          (unsigned)mi.uordblks, (unsigned)mi.fordblks);
#ifdef CONFIG_SYS_HEAP_RUNTIME_STATS
    extern struct k_heap _system_heap;
    struct sys_memory_stats ms;
    if (sys_heap_runtime_stats_get(&_system_heap.heap, &ms) == 0)
        reply("  k_malloc used=%u free=%u most=%u",
              (unsigned)ms.allocated_bytes, (unsigned)ms.free_bytes,
              (unsigned)ms.max_allocated_bytes);
#endif
    reply("  replies dropped=%lu, log lines dropped=%lu",
          (unsigned long)outDropped, (unsigned long)tetraLog_dropped());
}

static void setFrequency(uint32_t hz)
{
    pthread_mutex_lock(&state_mutex);
    state.channel.rx_frequency = hz;
    state.channel.tx_frequency = hz;
    pthread_mutex_unlock(&state_mutex);
    ui_rtxSyncRequest = true;
    ui_pushEvent(EVENT_STATUS, 0);
}

void pclink_debugCommand(char *cmd)
{
    char *argv[4] = { 0 };
    int argc = 0;
    for (char *tok = strtok(cmd, " \t"); tok && argc < 4;
         tok = strtok(NULL, " \t"))
        argv[argc++] = tok;
    if (argc == 0)
        return;
    const char *c = argv[0];

    if (!strcmp(c, "help") || !strcmp(c, "?")) {
        help();
    } else if (!strcmp(c, "s")) {
        status();
    } else if (!strcmp(c, "a") && argc == 2) {
        autoMs = strtoul(argv[1], NULL, 0);
        if (autoMs != 0 && autoMs < AUTO_MIN_MS)
            autoMs = AUTO_MIN_MS;
        autoNext = k_uptime_get();
        reply("a %lu", (unsigned long)autoMs);
    } else if (!strcmp(c, "f") && argc == 2) {
        unsigned long hz = strtoul(argv[1], NULL, 0);
        if (hz < 100000000UL || hz > 1000000000UL) {
            reply("E f: 100000000 to 1000000000 Hz");
            return;
        }
        setFrequency(hz);
        reply("f %lu", hz);
    } else if (!strcmp(c, "fo")) {
        if (argc == 2) {
            long hz = strtol(argv[1], NULL, 0);
            if (hz < -20000 || hz > 20000) {
                reply("E fo: -20000 to 20000 Hz");
                return;
            }
            c62_setRxOffset(hz);
        }
        reply("fo %ld", (long)c62_getRxOffset());
    } else if (!strcmp(c, "v") && argc == 2) {
        int v = atoi(argv[1]);
        v = v < 0 ? 0 : (v > 15 ? 15 : v);
        pthread_mutex_lock(&state_mutex);
        state.volume = v * 17;
        pthread_mutex_unlock(&state_mutex);
        reply("v %d", v);
    } else if (!strcmp(c, "rr") && argc == 2) {
        unsigned long reg = strtoul(argv[1], NULL, 16);
        if (reg > 0x7f) {
            reply("E rr: register 0 to 7f");
            return;
        }
        reply("rr %02lx = %04x", reg, BK4819_readReg(&c62_bk4819, reg));
    } else if (!strcmp(c, "rw") && argc == 3) {
        unsigned long reg = strtoul(argv[1], NULL, 16);
        unsigned long val = strtoul(argv[2], NULL, 16);
        if (reg > 0x7f || val > 0xffff) {
            reply("E rw: register 0 to 7f, value 0 to ffff");
            return;
        }
        BK4819_writeReg(&c62_bk4819, reg, val);
        reply("rw %02lx = %04x (until the driver sets it again)", reg,
              BK4819_readReg(&c62_bk4819, reg));
    } else if (!strcmp(c, "regs")) {
        regs();
#ifdef CONFIG_THREAD_MONITOR
    } else if (!strcmp(c, "th")) {
        threadList();
#endif
    } else if (!strcmp(c, "mem")) {
        memory();
    } else if (!strcmp(c, "log")) {
        tetraLog_requestHistory();
        reply("log: stored lines follow");
#ifdef CONFIG_TETRA
    } else if (!strcmp(c, "t")) {
        tetraDetail();
    } else if (!strcmp(c, "cells")) {
        tetraCells();
    } else if (!strcmp(c, "dm")) {
        tetraDmo();
    } else if (!strcmp(c, "search")) {
        tetraStatus_requestSearch();
        reply("search requested");
    } else if (!strcmp(c, "skip")) {
        tetraStatus_requestSkip();
        reply("skip requested");
    } else if (!strcmp(c, "r")) {
        bool seed = argc < 2 || argv[1][0] != '0';
        tetra_requestReset(seed);
        reply("r %d", seed);
    } else if (!strcmp(c, "p")) {
        params(argc, argv);
    } else if (!strcmp(c, "rxg")) {
        if (argc == 2) {
            c62_setTetraRxGain((uint8_t)strtoul(argv[1], NULL, 0));
#ifdef CONFIG_TETRA_LOG
            /* In the log too, to tell the readings at each gain apart */
            tetraLog_printf(k_uptime_get(), "rxg %u", c62_getTetraRxGain());
#endif
        }
        reply("rxg %u (63 = 0 dB, about 0.5 dB a step)", c62_getTetraRxGain());
#ifdef CONFIG_TETRA_AFC
    } else if (!strcmp(c, "afc")) {
        if (argc == 2)
            pclink_settingsSet("tafc", argv[1][0] == '0' ? "0" : "1");
        reply("afc %d stored=%dHz", !state.settings.tetraAfcOff,
              (int)state.settings.tetraAfcOffset);
    } else if (!strcmp(c, "afcset") && argc == 2) {
        tetra_setAfc(strtol(argv[1], NULL, 0));
        reply("afcset: correction and stored %dHz",
              (int)state.settings.tetraAfcOffset);
#endif
#endif
#ifdef CONFIG_DMR_RX
    } else if (!strcmp(c, "dmr")) {
        dmrStatus();
#endif
#ifdef CONFIG_NXDN_RX
    } else if (!strcmp(c, "nxdn")) {
        nxdnStatus();
#endif
#ifdef CONFIG_P25_RX
    } else if (!strcmp(c, "p25")) {
        p25Status();
#endif
    } else {
        reply("E %s: not a command, try help", c);
    }
}

void pclink_debugTick(void)
{
    if (autoMs == 0)
        return;
    int64_t now = k_uptime_get();
    if (now < autoNext)
        return;
    autoNext = now + autoMs;
    status();
}
