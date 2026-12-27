/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * A small preemptive kernel: fixed priorities, mutexes with priority
 * inheritance, condition variables and sleeping. Threads switch in PendSV.
 */

#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include "at32f403a.h"
#include "interfaces/delays.h"
#include "kernel.h"

/* Idle, main, rtx, UI, TETRA's speech, the other modes' decoder and what feeds
 * the speaker from it */
#define MAX_THREADS 7
#define STACK_FILL 0x5AFE5AFEu

enum { READY, SLEEPING, ON_MUTEX, ON_COND, ON_JOIN, ENDED, JOINED };

struct kThread {
    uint32_t *sp; /* First: PendSV uses it */
    uint8_t state;
    uint8_t priority; /* As given */
    uint8_t runs;     /* With what it inherits from who waits for its mutex */
    uint32_t wake;    /* Tick to wake at */
    pthread_mutex_t *mutex;
    pthread_cond_t *cond;
    struct kThread *joins;
    uint32_t *stack;
};

static struct kThread threads[MAX_THREADS];
static unsigned nThreads;
struct kThread *kCurrent; /* Used by PendSV_Handler */

static volatile uint32_t ticks, ticksHigh;
static bool running;

static uint32_t idleStack[64] __attribute__((aligned(8)));

static inline uint32_t irqSave(void)
{
    uint32_t primask;
    __asm__ volatile("mrs %0, primask\n cpsid i" : "=r"(primask)::"memory");
    return primask;
}

static inline void irqRestore(uint32_t primask)
{
    /* A switch asked for happens before the next instruction */
    __asm__ volatile("msr primask, %0\n isb" ::"r"(primask) : "memory");
}

/* The thread that should run now */
static struct kThread *pick(void)
{
    struct kThread *best = NULL;
    for (unsigned i = 0; i < nThreads; i++) {
        struct kThread *t = &threads[i];
        if (t->state == READY && (best == NULL || t->runs < best->runs))
            best = t;
    }
    return best;
}

/* Interrupts off: ask for a switch if another thread should run */
static void reschedule(void)
{
    if (running && pick() != kCurrent)
        SCB_ICSR = 1u << 28; /* PendSV, once interrupts are on */
}

/* Called by PendSV_Handler with interrupts off */
struct kThread *kernel_pick(void)
{
    return pick();
}

__attribute__((naked)) void PendSV_Handler(void)
{
    __asm__ volatile(
        "mrs r0, psp                \n"
        "ldr r3, =kCurrent          \n"
        "ldr r2, [r3]               \n"
        "cbz r2, 1f                 \n" /* The first switch saves nothing */
        "tst lr, #0x10              \n"
        "it eq                      \n"
        "vstmdbeq r0!, {s16-s31}    \n"
        "stmdb r0!, {r4-r11, lr}    \n"
        "str r0, [r2]               \n"
        "1:                         \n"
        "push {r3, lr}              \n"
        "cpsid i                    \n"
        "bl kernel_pick             \n"
        "pop {r3, lr}               \n"
        "str r0, [r3]               \n"
        "cpsie i                    \n"
        "ldr r0, [r0]               \n"
        "ldmia r0!, {r4-r11, lr}    \n"
        "tst lr, #0x10              \n"
        "it eq                      \n"
        "vldmiaeq r0!, {s16-s31}    \n"
        "msr psp, r0                \n"
        "isb                        \n"
        "bx lr                      \n"
        ".ltorg                     \n");
}

void SysTick_Handler(void)
{
    WDT_CMD = WDT_RELOAD;
    if (++ticks == 0)
        ticksHigh++;
    platform_tick();

    uint32_t s = irqSave();
    for (unsigned i = 0; i < nThreads; i++) {
        struct kThread *t = &threads[i];
        if (t->state == SLEEPING && (int32_t)(ticks - t->wake) >= 0)
            t->state = READY;
    }
    reschedule();
    irqRestore(s);
}

/* A thread's function returned: its place is free once it is joined */
static void threadEnd(void)
{
    irqSave();
    kCurrent->state = ENDED;
    for (unsigned i = 0; i < nThreads; i++)
        if (threads[i].state == ON_JOIN && threads[i].joins == kCurrent)
            threads[i].state = READY;
    SCB_ICSR = 1u << 28;
    __asm__ volatile("cpsie i\n isb");
    for (;;)
        ;
}

static struct kThread *addThread(void *(*entry)(void *), void *arg,
                                 uint32_t *stack, size_t size, int priority)
{
    size_t words = size / 4;
    for (size_t i = 0; i < words; i++)
        stack[i] = STACK_FILL;

    uint32_t *sp = (uint32_t *)(((uintptr_t)&stack[words]) & ~7u);
    *--sp = 0x01000000;                /* xPSR: Thumb */
    *--sp = (uint32_t)entry & ~1u;     /* PC */
    *--sp = (uint32_t)threadEnd;       /* LR */
    sp -= 4;                           /* r12, r3, r2, r1 */
    *--sp = (uint32_t)arg;             /* r0 */
    *--sp = 0xFFFFFFFD;                /* Return to a thread, no FPU state */
    sp -= 8;                           /* r4 to r11 */

    uint32_t s = irqSave();
    unsigned n = 0;
    while (n < nThreads && threads[n].state != JOINED)
        n++;
    if (n >= MAX_THREADS) {
        irqRestore(s);
        return NULL;
    }
    struct kThread *t = &threads[n];
    t->sp = sp;
    t->state = READY;
    t->priority = (uint8_t)priority;
    t->runs = t->priority;
    t->mutex = NULL;
    t->cond = NULL;
    t->stack = stack;
    if (n == nThreads)
        nThreads++;
    reschedule();
    irqRestore(s);
    return t;
}

static void *idle(void *arg)
{
    (void)arg;
    for (;;)
        __asm__ volatile("wfi");
    return NULL;
}

void kernel_startTick(void)
{
    /* PendSV last, the tick just before it */
    SCB_SHPR3 = (0xF0u << 16) | (0xE0u << 24);
    SYSTICK_LOAD = CPU_HZ / 1000 - 1;
    SYSTICK_VAL = 0;
    SYSTICK_CTRL = 7;
}

void kernel_start(void *(*entry)(void *))
{
    extern uint32_t _main_stack[], _main_stack_end[];
    addThread(idle, NULL, idleStack, sizeof(idleStack), 255);
    addThread(entry, NULL, _main_stack,
              (size_t)((char *)_main_stack_end - (char *)_main_stack),
              KERNEL_PRIO_MAIN);
    uint32_t s = irqSave();
    running = true;
    SCB_ICSR = 1u << 28;
    irqRestore(s);
    for (;;)
        ;
}

int kernel_stackFree(unsigned thread)
{
    if (thread >= nThreads)
        return -1;
    const uint32_t *p = threads[thread].stack;
    int n = 0;
    while (p[n] == STACK_FILL)
        n++;
    return n * 4;
}

/* ---- interfaces/delays.h ---- */

long long getTick()
{
    uint32_t s = irqSave();
    long long t = ((long long)ticksHigh << 32) | ticks;
    irqRestore(s);
    return t;
}

void delayUs(unsigned int useconds)
{
    /* The tick's own counter, which counts down */
    const uint32_t period = CPU_HZ / 1000;
    uint64_t left = (uint64_t)useconds * (CPU_HZ / 1000000);
    uint32_t last = SYSTICK_VAL;
    while (left > 0) {
        uint32_t now = SYSTICK_VAL;
        uint32_t passed = (last >= now) ? last - now : last + period - now;
        last = now;
        left = (passed >= left) ? 0 : left - passed;
    }
}

static void sleepTicks(uint32_t until)
{
    uint32_t s = irqSave();
    if ((int32_t)(ticks - until) < 0) {
        kCurrent->wake = until;
        kCurrent->state = SLEEPING;
        reschedule();
    }
    irqRestore(s);
}

void delayMs(unsigned int mseconds)
{
    if (running)
        sleepTicks(ticks + mseconds + 1);
    else
        delayUs(mseconds * 1000);
}

void sleepFor(unsigned int seconds, unsigned int mseconds)
{
    delayMs(seconds * 1000 + mseconds);
}

void sleepUntil(long long timestamp)
{
    if (timestamp > getTick())
        sleepTicks((uint32_t)timestamp);
}

/* ---- pthread.h ---- */

int pthread_attr_init(pthread_attr_t *attr)
{
    attr->stack = NULL;
    attr->size = 0;
    attr->priority = KERNEL_PRIO_UI;
    return 0;
}

int pthread_attr_setstack(pthread_attr_t *attr, void *stack, size_t size)
{
    attr->stack = stack;
    attr->size = size;
    return 0;
}

int pthread_attr_setstacksize(pthread_attr_t *attr, size_t size)
{
    attr->size = size;
    return 0;
}

int pthread_attr_setschedparam(pthread_attr_t *attr,
                               const struct sched_param *param)
{
    attr->priority = param->sched_priority;
    return 0;
}

int pthread_create(pthread_t *thread, const pthread_attr_t *attr,
                   void *(*start)(void *), void *arg)
{
    if (attr == NULL || attr->stack == NULL)
        return EINVAL;
    struct kThread *t = addThread(start, arg, attr->stack, attr->size,
                                  attr->priority);
    if (t == NULL)
        return EAGAIN;
    *thread = t;
    return 0;
}

void kernel_setPriority(int priority)
{
    if (!running)
        return;
    uint32_t s = irqSave();
    /* Higher for a mutex it holds: that stays until it lets go */
    if (kCurrent->runs == kCurrent->priority || priority < kCurrent->runs)
        kCurrent->runs = (uint8_t)priority;
    kCurrent->priority = (uint8_t)priority;
    reschedule();
    irqRestore(s);
}

pthread_t pthread_self(void)
{
    return kCurrent;
}

int pthread_join(pthread_t thread, void **value)
{
    if (value != NULL)
        *value = NULL; /* Not kept */
    uint32_t s = irqSave();
    while (thread->state != ENDED) {
        kCurrent->joins = thread;
        kCurrent->state = ON_JOIN;
        reschedule();
        irqRestore(s); /* The switch happens here */
        s = irqSave();
    }
    thread->state = JOINED;
    irqRestore(s);
    return 0;
}

int pthread_detach(pthread_t thread)
{
    (void)thread;
    return 0;
}

int pthread_mutex_init(pthread_mutex_t *mutex, const pthread_mutexattr_t *attr)
{
    (void)attr;
    mutex->owner = NULL;
    return 0;
}

int pthread_mutex_destroy(pthread_mutex_t *mutex)
{
    (void)mutex;
    return 0;
}

/* Before the kernel runs there is one thread, and nothing to lock out */
int pthread_mutex_trylock(pthread_mutex_t *mutex)
{
    if (!running)
        return 0;
    uint32_t s = irqSave();
    int ret = (mutex->owner == NULL) ? 0 : EBUSY;
    if (ret == 0)
        mutex->owner = kCurrent;
    irqRestore(s);
    return ret;
}

int pthread_mutex_lock(pthread_mutex_t *mutex)
{
    if (!running)
        return 0;
    uint32_t s = irqSave();
    while (mutex->owner != NULL) {
        if (mutex->owner->runs > kCurrent->runs)
            mutex->owner->runs = kCurrent->runs;
        kCurrent->mutex = mutex;
        kCurrent->state = ON_MUTEX;
        reschedule();
        irqRestore(s); /* The switch happens here */
        s = irqSave();
    }
    mutex->owner = kCurrent;
    irqRestore(s);
    return 0;
}

int pthread_mutex_unlock(pthread_mutex_t *mutex)
{
    if (!running)
        return 0;
    uint32_t s = irqSave();
    mutex->owner = NULL;
    kCurrent->runs = kCurrent->priority;
    for (unsigned i = 0; i < nThreads; i++) {
        struct kThread *t = &threads[i];
        if (t->state != ON_MUTEX)
            continue;
        if (t->mutex == mutex)
            t->state = READY;
        else if (t->mutex->owner == kCurrent && t->runs < kCurrent->runs)
            kCurrent->runs = t->runs; /* For another mutex still held */
    }
    reschedule();
    irqRestore(s);
    return 0;
}

int pthread_cond_init(pthread_cond_t *cond, const pthread_condattr_t *attr)
{
    (void)attr;
    cond->wakes = 0;
    return 0;
}

int pthread_cond_destroy(pthread_cond_t *cond)
{
    (void)cond;
    return 0;
}

int pthread_cond_wait(pthread_cond_t *cond, pthread_mutex_t *mutex)
{
    uint32_t s = irqSave();
    kCurrent->cond = cond;
    kCurrent->state = ON_COND;
    pthread_mutex_unlock(mutex); /* Asks for the switch, */
    irqRestore(s);               /* which happens here */
    return pthread_mutex_lock(mutex);
}

static void wake(pthread_cond_t *cond, bool all)
{
    uint32_t s = irqSave();
    cond->wakes++;
    for (;;) {
        struct kThread *best = NULL;
        for (unsigned i = 0; i < nThreads; i++) {
            struct kThread *t = &threads[i];
            if (t->state == ON_COND && t->cond == cond
                && (best == NULL || t->runs < best->runs))
                best = t;
        }
        if (best == NULL)
            break;
        best->state = READY;
        if (!all)
            break;
    }
    reschedule();
    irqRestore(s);
}

int pthread_cond_signal(pthread_cond_t *cond)
{
    wake(cond, false);
    return 0;
}

int pthread_cond_broadcast(pthread_cond_t *cond)
{
    wake(cond, true);
    return 0;
}

/* ---- newlib's heap, which printf of a float uses: one thread at a time ---- */

struct _reent;
static uint32_t heapIrq;
static unsigned heapDepth;

void __malloc_lock(struct _reent *r)
{
    (void)r;
    uint32_t s = irqSave();
    if (heapDepth++ == 0)
        heapIrq = s;
}

void __malloc_unlock(struct _reent *r)
{
    (void)r;
    if (--heapDepth == 0)
        irqRestore(heapIrq);
}
