/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RT950_PTHREAD_H
#define RT950_PTHREAD_H

/*
 * The part of POSIX threads that OpenRTX uses, on the kernel of kernel.c:
 * preemptive, the highest priority thread that is ready runs. In place of
 * newlib's header, which has nothing on a bare Cortex-M.
 */

#include <stddef.h>
#include <stdint.h>
#include <sys/sched.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

struct kThread;
typedef struct kThread *pthread_t;

typedef struct {
    struct kThread *owner;
} pthread_mutex_t;

typedef struct {
    uint32_t wakes; /* Signals so far; who waits is in its thread */
} pthread_cond_t;

typedef struct {
    void *stack;
    size_t size;
    int priority;
} pthread_attr_t;

typedef int pthread_mutexattr_t;
typedef int pthread_condattr_t;

#define PTHREAD_MUTEX_INITIALIZER { NULL }
#define PTHREAD_COND_INITIALIZER { 0 }

int pthread_attr_init(pthread_attr_t *attr);
int pthread_attr_setstack(pthread_attr_t *attr, void *stack, size_t size);
int pthread_attr_setstacksize(pthread_attr_t *attr, size_t size);
int pthread_attr_setschedparam(pthread_attr_t *attr,
                               const struct sched_param *param);

/** The stack must have been given with pthread_attr_setstack() */
int pthread_create(pthread_t *thread, const pthread_attr_t *attr,
                   void *(*start)(void *), void *arg);
pthread_t pthread_self(void);
/** What the thread returned is not kept: NULL */
int pthread_join(pthread_t thread, void **value);
int pthread_detach(pthread_t thread);

int pthread_mutex_init(pthread_mutex_t *mutex, const pthread_mutexattr_t *attr);
int pthread_mutex_destroy(pthread_mutex_t *mutex);
int pthread_mutex_lock(pthread_mutex_t *mutex);
int pthread_mutex_trylock(pthread_mutex_t *mutex);
int pthread_mutex_unlock(pthread_mutex_t *mutex);

int pthread_cond_init(pthread_cond_t *cond, const pthread_condattr_t *attr);
int pthread_cond_destroy(pthread_cond_t *cond);
int pthread_cond_wait(pthread_cond_t *cond, pthread_mutex_t *mutex);
int pthread_cond_signal(pthread_cond_t *cond);
int pthread_cond_broadcast(pthread_cond_t *cond);

#ifdef __cplusplus
}
#endif

#endif /* RT950_PTHREAD_H */
