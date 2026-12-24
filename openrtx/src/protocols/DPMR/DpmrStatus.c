/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <pthread.h>
#include <string.h>
#include "protocols/DPMR/DpmrStatus.h"

static pthread_mutex_t statusMutex = PTHREAD_MUTEX_INITIALIZER;
static struct dpmrStatus status;
/* The call on was stopped on the keypad, or is on another channel code:
 * hidden and silent until it ends */
static bool stopped;
static bool filtered;
static volatile uint8_t codeFilter; /* Code + 1, 0 any */

void dpmr_getStatus(struct dpmrStatus *out)
{
    pthread_mutex_lock(&statusMutex);
    *out = status;
    pthread_mutex_unlock(&statusMutex);
}

const struct dpmrStatusCall *dpmr_shownCall(const struct dpmrStatus *s,
                                            long long now)
{
    if (s->current.active)
        return &s->current;
    if (s->nRecent > 0 && !s->recentStopped
        && now - s->recent[0].last < DPMR_STATUS_HANG_MS)
        return &s->recent[0];
    return NULL;
}

const char *dpmr_silentText(const struct dpmrStatusCall *c)
{
    if (c->call.mode >= DPMR_M_DATA1 && c->call.mode <= DPMR_M_PACKET)
        return "Data";
    if (c->call.otherVocoder)
        return "No codec";
    if (!c->call.scrambled || c->key == DPMR_KEY_OK)
        return NULL;
    return (c->key == DPMR_KEY_WRONG) ? "Wrong key" : "Scrambled";
}

void dpmrStatus_setCode(uint8_t code)
{
    codeFilter = (code <= DPMR_CODES) ? code : 0;
}

uint8_t dpmrStatus_code(void)
{
    return codeFilter;
}

static bool wanted(const struct dpmrCall *c)
{
    uint8_t code = codeFilter;
    return code == 0 || (c->codeKnown && c->code == code - 1);
}

void dpmrStatus_reset(uint32_t freq)
{
    pthread_mutex_lock(&statusMutex);
    status.locked = false;
    memset(&status.current, 0, sizeof(status.current));
    status.recentStopped = true;
    status.symbolError = 0;
    status.goodFrames = 0;
    status.badFrames = 0;
    status.tunedHz = freq;
    stopped = false;
    filtered = false;
    pthread_mutex_unlock(&statusMutex);
}

/** Add a call that ended to the recent ones, newest first */
static void addRecent(const struct dpmrStatusCall *c)
{
    struct dpmrStatusCall e = *c;

    e.active = false;
    /* The same call again (talk and pause) replaces its entry */
    for (uint8_t i = 0; i < status.nRecent; i++) {
        const struct dpmrCall *o = &status.recent[i].call;
        if (o->ownKnown && e.call.ownKnown && o->own == e.call.own
            && o->calledKnown == e.call.calledKnown
            && o->called == e.call.called) {
            memmove(&status.recent[i], &status.recent[i + 1],
                    (status.nRecent - i - 1u) * sizeof(status.recent[0]));
            status.nRecent--;
            break;
        }
    }
    if (status.nRecent == DPMR_STATUS_RECENT)
        status.nRecent--;
    memmove(&status.recent[1], &status.recent[0],
            status.nRecent * sizeof(status.recent[0]));
    status.recent[0] = e;
    status.nRecent++;
    status.recentStopped = false;
}

bool dpmrStatus_stopCall(long long now)
{
    pthread_mutex_lock(&statusMutex);
    struct dpmrStatusCall *s = &status.current;
    bool on = s->active;
    if (on) {
        stopped = true;
        s->last = now;
        s->active = false;
        addRecent(s);
        status.recentStopped = true;
    } else if (status.nRecent > 0 && !status.recentStopped
               && now - status.recent[0].last < DPMR_STATUS_HANG_MS) {
        status.recentStopped = true;
        on = true;
    }
    pthread_mutex_unlock(&statusMutex);
    return on;
}

static bool callEvent(const struct dpmrEvent *ev, long long now)
{
    struct dpmrStatusCall *s = &status.current;
    const struct dpmrCall *c = &ev->u.call.call;

    if (ev->u.call.what == DPMR_CALL_START)
        stopped = false;
    if (ev->u.call.what == DPMR_CALL_END) {
        bool shown = !stopped && !filtered;
        if (shown && s->active) {
            s->call = *c;
            s->last = now;
            s->active = false;
            addRecent(s);
        }
        stopped = false;
        filtered = false;
        return shown;
    }
    if (stopped)
        return false;
    filtered = !wanted(c);
    if (filtered) {
        s->active = false;
        return false;
    }
    if (ev->u.call.what == DPMR_CALL_START || !s->active) {
        s->start = now;
        s->key = DPMR_KEY_UNUSED;
    }
    s->call = *c;
    s->last = now;
    s->active = true;
    return true;
}

bool dpmrStatus_onEvent(const struct dpmrEvent *ev, long long now)
{
    bool pass = true;
    pthread_mutex_lock(&statusMutex);
    switch (ev->type) {
        case DPMR_EV_LOCK:
            status.locked = ev->u.lock.locked;
            break;
        case DPMR_EV_CALL:
            pass = callEvent(ev, now);
            break;
        case DPMR_EV_VOICE:
            pass = !stopped && !filtered;
            if (pass && status.current.active)
                status.current.last = now;
            break;
        case DPMR_EV_HEADER:
            break;
    }
    pthread_mutex_unlock(&statusMutex);
    return pass;
}

void dpmrStatus_setKey(enum dpmrKeyState key)
{
    pthread_mutex_lock(&statusMutex);
    status.current.key = key;
    pthread_mutex_unlock(&statusMutex);
}

void dpmrStatus_setLink(const struct dpmrLink *l)
{
    float pct = l->error * 100.0f;
    pthread_mutex_lock(&statusMutex);
    status.symbolError = (uint16_t)((pct > 999.0f) ? 999.0f : pct);
    status.inverted = l->demod.inverted;
    status.goodFrames = l->goodFrames;
    status.badFrames = l->badFrames;
    pthread_mutex_unlock(&statusMutex);
}
