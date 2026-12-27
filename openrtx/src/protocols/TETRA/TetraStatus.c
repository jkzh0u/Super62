/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include "protocols/TETRA/TetraSds.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <tetra/tetra.h>
#include "interfaces/delays.h"
#include "protocols/TETRA/TetraActivity.h"
#include "protocols/TETRA/TetraConfig.h"
#include "protocols/TETRA/TetraFocus.h"
#include "protocols/TETRA/TetraIds.h"
#include "protocols/TETRA/TetraSpeech.h"
#include "protocols/TETRA/TetraStatus.h"

/* A call is shown this long after its last activity, if no release is seen */
#define CALL_TIMEOUT_MS 10000
#define VOICE_TIMEOUT_MS 1000

static pthread_mutex_t statusMutex = PTHREAD_MUTEX_INITIALIZER;
static struct tetraStatus status; /* Under statusMutex */
static bool huntRunning;          /* A hunt's progress is in status */
/* The cells the hunts found, for the finder's History (RAM only) */
static struct tetraHuntHistory history;
static long long lastCall;        /* Tick of the last call activity */
static long long lastVoice;       /* Tick of the last traffic slot */
static struct tetraFocus focus;   /* The call played and shown */
/* Messages received, a ring: the next one goes at msgNext */
#define MESSAGE_REPEAT_MS 30000
/* Read only up to msgCount: no need to clear it, so it can be in PSRAM */
#ifdef CONFIG_TETRA_STATUS_SECTION
static struct tetraMessage messages[TETRA_MESSAGES_KEPT]
    __attribute__((section(CONFIG_TETRA_STATUS_SECTION)));
#else
static struct tetraMessage messages[TETRA_MESSAGES_KEPT];
#endif
static uint8_t msgNext;
static uint8_t msgCount;

/* Activity log: calls and talk time per talkgroup since power on. Every
 * call heard, whatever the filter. */
static struct tetraActivity activity;

bool tetraStatus_callNow(uint16_t *callId, uint32_t *dst, uint32_t *talker,
                         bool *group, uint16_t *la)
{
    pthread_mutex_lock(&statusMutex);
    bool call = status.call;
    *callId = status.callId;
    *dst = status.callDst;
    *talker = status.talker;
    *group = status.callGroup;
    *la = status.la;
    pthread_mutex_unlock(&statusMutex);
    return call;
}

bool tetraStatus_timeNow(uint16_t *year, uint16_t *day, uint32_t *sec,
                         bool *local)
{
    pthread_mutex_lock(&statusMutex);
    bool known = status.time;
    uint32_t s = status.timeOfDay
               + (uint32_t)((getTick() - status.timeTick) / 1000);
    *year = status.timeYear;
    *day = (uint16_t)(status.timeDay + s / 86400);
    *sec = s % 86400;
    *local = status.timeLocal;
    pthread_mutex_unlock(&statusMutex);
    return known;
}

void tetra_getStatus(struct tetraStatus *out)
{
    pthread_mutex_lock(&statusMutex);
    long long now = getTick();
    status.call = status.call && (now - lastCall < CALL_TIMEOUT_MS);
    status.voice = status.call && (now - lastVoice < VOICE_TIMEOUT_MS);
    *out = status;
    pthread_mutex_unlock(&statusMutex);
}

/**
 * Copy UTF-8 text as printable ASCII: other characters become '?'.
 */
static void toAscii(char *dst, size_t len, const char *src)
{
    size_t n = 0;
    while (*src != '\0' && n + 1 < len) {
        unsigned char c = (unsigned char)*src++;
        if (c >= 0x80) {
            /* Skip the continuation bytes of a multi-byte character */
            while (((unsigned char)*src & 0xc0) == 0x80)
                src++;
            c = '?';
        } else if (c < 0x20) {
            c = ' ';
        }
        dst[n++] = (char)c;
    }
    dst[n] = '\0';
}

static void onSds(const struct tetra_sds *s)
{
    char text[160];

    text[0] = '\0';
    if (s->type == TETRA_SDS_STATUS) {
        snprintf(text, sizeof(text), "Status %u", s->status);
    } else if (s->type == TETRA_SDS_UDD4) {
        struct tetra_sds_text t;
        if (tetra_sds_parse_text(s, &t) == 0) {
            bool header = tetraSds_skipHeader(&t, NULL);
            if (tetra_sds_text_utf8(&t, text, sizeof(text)) < 0
                || !tetraSds_isText(text, header))
                text[0] = '\0'; /* Binary, or a dispatch ping */
        }
    }
    if (text[0] == '\0')
        return; /* Location reports and binary data are not shown */

    toAscii(status.sds, sizeof(status.sds), text);
    tetraSds_trim(status.sds);
    status.sdsSrc = s->src_ssi;
    status.sdsTime = getTick();

    /* The history, with up to 127 characters of the text: the same text
     * from the same sender soon after counts as a repeat */
    char full[sizeof(messages[0].text)];
    toAscii(full, sizeof(full), text);
    tetraSds_trim(full);
    struct tetraMessage *last =
        &messages[(msgNext + TETRA_MESSAGES_KEPT - 1) % TETRA_MESSAGES_KEPT];
    if (msgCount > 0 && last->src == s->src_ssi && strcmp(last->text, full) == 0
        && status.sdsTime - last->time < MESSAGE_REPEAT_MS) {
        if (last->repeats < 255)
            last->repeats++;
        return;
    }
    struct tetraMessage *m = &messages[msgNext];
    m->src = s->src_ssi;
    m->dst = s->dst_ssi;
    m->time = status.sdsTime;
    m->repeats = 0;
    memcpy(m->text, full, sizeof(m->text));
    msgNext = (msgNext + 1) % TETRA_MESSAGES_KEPT;
    if (msgCount < TETRA_MESSAGES_KEPT)
        msgCount++;
}

uint8_t tetraStatus_messageCount(void)
{
    pthread_mutex_lock(&statusMutex);
    uint8_t n = msgCount;
    pthread_mutex_unlock(&statusMutex);
    return n;
}

uint8_t tetraStatus_activityCount(void)
{
    pthread_mutex_lock(&statusMutex);
    uint8_t n = activity.count;
    pthread_mutex_unlock(&statusMutex);
    return n;
}

bool tetraStatus_activity(uint8_t n, struct tetraActivityEntry *out)
{
    pthread_mutex_lock(&statusMutex);
    long long now = getTick();
    tetraActivity_update(&activity, now);
    bool ok = tetraActivity_get(&activity, n, now, out);
    pthread_mutex_unlock(&statusMutex);
    return ok;
}

bool tetraStatus_message(uint8_t n, struct tetraMessage *out)
{
    bool ok = false;

    pthread_mutex_lock(&statusMutex);
    if (n < msgCount) {
        *out = messages[(msgNext + TETRA_MESSAGES_KEPT - 1 - n)
                        % TETRA_MESSAGES_KEPT];
        ok = true;
    }
    pthread_mutex_unlock(&statusMutex);
    return ok;
}

/** Neighbour cells, load and time, for the field test screen */
static void onNetwork(const struct tetra_network *nw)
{
    uint8_t n = 0;

    status.load = nw->load;
    for (unsigned i = 0; i < nw->nneighbours && n < TETRA_STATUS_NEIGHBOURS;
         i++) {
        const struct tetra_neighbour *nb = &nw->neighbour[i];
        struct tetraStatusNeighbour *d = &status.neighbour[n++];
        d->freq = nb->dl_freq_hz;
        d->carrier = nb->main_carrier;
        d->la = nb->la;
        d->load = nb->load;
        d->other = (nb->mcc != 0xffff && nb->mcc != status.mcc)
                || (nb->mnc != 0xffff && nb->mnc != status.mnc);
    }
    if (n != 0)
        status.nNeighbours = n;

    if (nw->has_time && nw->time_valid) {
        /* utc_s counts from the start of the year */
        long t = (long)nw->utc_s;
        unsigned year = nw->year;
        if (nw->offset_valid)
            t += (long)nw->offset_min * 60;
        unsigned yearDays =
            (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) ? 366 : 365;
        if (t < 0) {
            year--;
            yearDays = (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) ?
                           366 :
                           365;
            t += (long)yearDays * 86400;
        } else if (t >= (long)yearDays * 86400) {
            t -= (long)yearDays * 86400;
            year++;
        }
        long s = t % 86400;
        status.timeYear = (uint16_t)year;
        status.timeDay = (uint16_t)(t / 86400);
        status.time = true;
        status.timeLocal = nw->offset_valid;
        status.timeOfDay = (uint32_t)s;
        status.timeTick = getTick();
    }
}

/** What a call event means for the activity log */
static uint8_t activityWhat(enum tetra_call_what what)
{
    switch (what) {
        case TETRA_CALL_SETUP:
        case TETRA_CALL_LATE_ENTRY:
        case TETRA_CALL_RESTORE:
        case TETRA_CALL_TX_GRANTED:
        case TETRA_CALL_TX_CONTINUE:
            return TETRA_ACTIVITY_TALK;
        case TETRA_CALL_TX_CEASED:
        case TETRA_CALL_TX_WAIT:
        case TETRA_CALL_TX_INTERRUPT:
            return TETRA_ACTIVITY_CEASE;
        case TETRA_CALL_RELEASE:
            return TETRA_ACTIVITY_RELEASE;
        default:
            return TETRA_ACTIVITY_SEEN;
    }
}

static void onCall(const struct tetra_call *c)
{
    long long now = getTick();
    /* The call's own priority: any talkgroup can have an emergency */
    bool emergency = c->priority >= TETRA_PRIORITY_EMERGENCY;
    bool alarm = emergency || tetraIds_isAlarm(c->dst_ssi)
              || tetraIds_isAlarm(c->src_ssi);

    /* Uplink requests say nothing of what is heard */
    if (c->what != TETRA_CALL_TX_DEMAND)
        tetraActivity_note(&activity, activityWhat(c->what), c->call_id,
                           c->dst_ssi, c->group, now);

    if (c->what == TETRA_CALL_RELEASE) {
        tetraFocus_release(&focus, c->call_id);
        if (status.call && c->call_id == status.callId) {
            status.call = false;
            status.talker = 0;
            status.lastTalker = 0;
            status.callAlarm = status.callEmergency = false;
        }
        return;
    }

    if (c->what == TETRA_CALL_ALERT || c->what == TETRA_CALL_PROCEEDING)
        return;

    /* Every call goes to the recent calls */
    tetraCalls_note(&status.recent, c->dst_ssi, c->src_ssi, c->group, false,
                    c->encrypted, now);

    /* One call at a time is shown and played */
    if (!tetraFocus_offer(&focus, c->call_id, c->usage_marker, alarm, now))
        return;

    /* A new call identifier replaces the shown call; the same one for another
     * called party is a new call too (the release was missed) */
    if (!status.call || c->call_id != status.callId
        || (c->dst_ssi != 0 && status.callDst != 0
            && c->dst_ssi != status.callDst)) {
        status.callKindKnown = false;
        status.callDst = 0;
        status.talker = 0;
        status.lastTalker = 0;
        status.callEncrypted = status.callDecrypted = false;
        status.callAlarm = status.callEmergency = false;
    }

    if (c->what == TETRA_CALL_TX_CEASED)
        status.talker = 0;
    else if (c->src_ssi != 0)
        status.talker = status.lastTalker = c->src_ssi;

    status.call = true;
    status.callId = c->call_id;
    if (c->dst_ssi != 0) {
        status.callDst = c->dst_ssi;
        status.callGroup = c->group;
        status.callKindKnown |= c->group || c->what == TETRA_CALL_SETUP;
    }
    status.callEncrypted |= c->encrypted;
    status.callEmergency |= emergency;
    lastCall = now;

    /* An alarm: sound the alert once per call */
    if (alarm && !status.callAlarm) {
        status.callAlarm = true;
        if (tetraConfig_alarmBeep())
            tetraSpeech_alert();
    }
}

/**
 * A traffic slot of a call.
 *
 * @return true if it belongs to the call played and shown.
 */
static bool onTraffic(const struct tetra_traffic *t)
{
    long long now = getTick();

    /* Speech flowing, whichever call is played */
    tetraActivity_note(&activity, TETRA_ACTIVITY_TALK, t->call_id, 0, false,
                       now);

    /* On a followed call's carrier, all traffic is that call's: it keeps
       the focus while it talks, so another call's setup heard there does
       not replace what is shown */
    if (status.followHz != 0)
        tetraFocus_hold(&focus, now);
    else if (!tetraFocus_offer(&focus, t->call_id, t->usage_marker, false,
                               now))
        return false;

    /*
     * Traffic of a call other than the one shown (or after its release),
     * the setup of which was not heard here: the shown call's called party,
     * talker and keys are not this call's. Its called party is taken from
     * what was heard of it, else left unknown, not another talkgroup's name.
     * On a followed carrier all traffic is the followed call's.
     */
    bool newCall = !status.call
                || (status.followHz == 0 && t->call_id != 0
                    && t->call_id != status.callId);

    /* A new transmission: after a pause, or another talker */
    if (newCall || now - lastVoice >= VOICE_TIMEOUT_MS
        || (t->talker_ssi != 0 && t->talker_ssi != status.talker))
        status.txStart = now;

    if (newCall) {
        uint16_t id = (t->call_id != 0) ? t->call_id : status.callId;
        uint32_t dst;
        bool group;

        status.callDst = 0;
        status.callKindKnown = false;
        status.callGroup = false;
        status.talker = 0;
        status.lastTalker = 0;
        status.callEncrypted = status.callDecrypted = false;
        status.callAlarm = status.callEmergency = false;
        status.callId = id;
        if (tetraActivity_openDst(&activity, id, &dst, &group)) {
            status.callDst = dst;
            status.callGroup = group;
            status.callKindKnown = group;
        }
    }

    if (t->talker_ssi != 0)
        status.talker = status.lastTalker = t->talker_ssi;
    status.callEncrypted |= t->encrypted;
    /* Ciphered and a key for it: heard as any other call */
    bool keyed = t->encrypted && t->cipher_keystream != NULL;
    status.callDecrypted |= keyed;
    status.call = true;
    lastCall = lastVoice = now;

    tetraCalls_note(&status.recent, status.callDst, status.talker,
                    status.callGroup,
                    (!t->encrypted || keyed) && t->circuit_type == 0,
                    t->encrypted, now);
    return true;
}

void tetraStatus_onEvent(void *user, const struct tetra_event *ev)
{
    bool play = false;

    (void)user;

    const bool dmo = ev->mode == TETRA_MODE_DMO;
    pthread_mutex_lock(&statusMutex);
    switch (ev->type) {
        case TETRA_EV_SYNC: {
            /* Not the other mode's receiver giving up */
            if (!ev->u.sync.locked && status.dmo != dmo)
                break;
            bool wasDmo = status.dmo;
            status.sync = ev->u.sync.locked;
            status.dmo = status.sync && dmo;
            status.relay = 0;
            status.dmoMni = 0;
            /* Lost, or the other mode now: the call was the last one's */
            if (!status.sync || status.dmo != wasDmo) {
                status.call = false;
                status.talker = 0;
                status.lastTalker = 0;
                tetraFocus_init(&focus);
            }
            break;
        }

        case TETRA_EV_PRESENCE:
            status.relay = ev->u.presence.comm;
            status.relayAddr = ev->u.presence.relay_addr;
            status.dmoMni = ev->u.presence.mni;
            break;

        case TETRA_EV_CELL: {
            const struct tetra_cell *c = ev->u.cell;
            status.cell = true;
            status.cellEvents++;
            status.mcc = c->mcc;
            status.mnc = c->mnc;
            status.colourCode = c->colour_code;
            if (c->have_sysinfo) {
                /*
                 * Moved to another cell: the UI says so, and where from,
                 * for a while
                 */
                if (status.sysinfo
                    && (status.la != c->location_area
                        || status.dlFreq != c->dl_freq_hz)) {
                    status.cellChanged = getTick();
                    status.prevLa = status.la;
                    status.prevDlFreq = status.dlFreq;
                }
                status.sysinfo = true;
                status.la = c->location_area;
                status.dlFreq = c->dl_freq_hz;
                status.airEncryption = c->air_encryption;
            }
            break;
        }

        case TETRA_EV_CALL:
            if (dmo) {
                status.relay = ev->u.call.comm;
                status.relayAddr = ev->u.call.relay_addr;
                status.dmoMni = ev->u.call.mni;
            }
            onCall(&ev->u.call);
            break;

        case TETRA_EV_TRAFFIC:
            play = onTraffic(&ev->u.traffic);
            break;

        case TETRA_EV_SDS:
            onSds(&ev->u.sds);
            break;

        case TETRA_EV_NETWORK:
            onNetwork(ev->u.network);
            break;

        default:
            break;
    }
    pthread_mutex_unlock(&statusMutex);

    /* Speech outside the status lock */
    if (play)
        tetraSpeech_traffic(&ev->u.traffic);
}

void tetraStatus_reset(void)
{
    pthread_mutex_lock(&statusMutex);
    /* Recent calls stay across frequency changes */
    struct tetraCalls recent = status.recent;
    /* ... and a hunt's progress and the networks it found */
    uint8_t huntPercent = status.huntPercent;
    bool huntAny = status.huntAny;
    bool huntRange = status.huntRange;
    uint8_t nNets = status.nNets;
    struct tetraStatusNet net[TETRA_STATUS_NETS];
    memcpy(net, status.net, sizeof(net));
    long long netsTime = status.netsTime;
    struct tetraStatusHunt hunt = status.hunt;
    memset(&status, 0, sizeof(status));
    status.hunt = hunt;
    status.recent = recent;
    status.roamState = TETRA_STATUS_NO_ROAM;
    status.huntPercent = huntRunning ? huntPercent : TETRA_STATUS_NO_HUNT;
    status.huntAny = huntAny;
    status.huntRange = huntRange;
    status.nNets = nNets;
    memcpy(status.net, net, sizeof(net));
    status.netsTime = netsTime;
    tetraFocus_init(&focus);
    pthread_mutex_unlock(&statusMutex);
}

void tetraStatus_lostSync(bool overrun)
{
    pthread_mutex_lock(&statusMutex);
    if (!status.dmo || overrun)
        status.sync = status.dmo = false;
    status.resyncs++;
    if (overrun)
        status.overruns++;
    pthread_mutex_unlock(&statusMutex);
}

void tetraStatus_setDemod(unsigned phaseErr, int carrierHz)
{
    pthread_mutex_lock(&statusMutex);
    status.phaseErr = phaseErr;
    status.carrierHz = carrierHz;
    pthread_mutex_unlock(&statusMutex);
}

void tetraStatus_endCall(void)
{
    pthread_mutex_lock(&statusMutex);
    tetraFocus_init(&focus);
    status.call = false;
    status.talker = 0;
    status.lastTalker = 0;
    status.callAlarm = status.callEmergency = false;
    pthread_mutex_unlock(&statusMutex);
}

void tetraStatus_setTuned(uint32_t freq)
{
    pthread_mutex_lock(&statusMutex);
    status.tunedHz = freq;
    pthread_mutex_unlock(&statusMutex);
}

void tetraStatus_setSearching(bool searching)
{
    pthread_mutex_lock(&statusMutex);
    status.searching = searching;
    pthread_mutex_unlock(&statusMutex);
}

void tetraStatus_setFollow(uint32_t freq)
{
    pthread_mutex_lock(&statusMutex);
    status.followHz = freq;
    pthread_mutex_unlock(&statusMutex);
}

void tetraStatus_setRoamState(uint8_t state)
{
    pthread_mutex_lock(&statusMutex);
    status.roamState = state;
    pthread_mutex_unlock(&statusMutex);
}

void tetraStatus_setMeasured(const struct tetraStatusMeasured *m, unsigned n)
{
    if (n > TETRA_STATUS_MEASURED)
        n = TETRA_STATUS_MEASURED;

    pthread_mutex_lock(&statusMutex);
    memcpy(status.measured, m, n * sizeof(m[0]));
    status.nMeasured = (uint8_t)n;
    status.measuredTime = getTick();
    pthread_mutex_unlock(&statusMutex);
}

void tetraStatus_setHunt(uint8_t percent, uint8_t mode)
{
    pthread_mutex_lock(&statusMutex);
    status.huntPercent = percent;
    status.huntAny = mode != TETRA_HUNT_AROUND;
    status.huntRange = mode == TETRA_HUNT_RANGE;
    huntRunning = percent != TETRA_STATUS_NO_HUNT;
    pthread_mutex_unlock(&statusMutex);
}

void tetraStatus_setHuntStep(uint8_t phase, uint8_t tryIndex, uint8_t tries,
                             uint32_t hz, uint32_t lo, uint32_t hi)
{
    pthread_mutex_lock(&statusMutex);
    status.hunt.phase = phase;
    status.hunt.tryIndex = tryIndex;
    status.hunt.tries = tries;
    status.hunt.hz = hz;
    status.hunt.lo = lo;
    status.hunt.hi = hi;
    pthread_mutex_unlock(&statusMutex);
}

void tetraStatus_setHuntResult(uint8_t result, uint32_t hz, uint16_t mcc,
                               uint16_t mnc, uint8_t nets)
{
    pthread_mutex_lock(&statusMutex);
    status.hunt.result = result;
    status.hunt.resultHz = hz;
    status.hunt.resultMcc = mcc;
    status.hunt.resultMnc = mnc;
    status.hunt.resultNets = nets;
    pthread_mutex_unlock(&statusMutex);
}

void tetraStatus_setNets(const struct tetraStatusNet *n, unsigned count)
{
    if (count > TETRA_STATUS_NETS)
        count = TETRA_STATUS_NETS;

    long long now = getTick();
    pthread_mutex_lock(&statusMutex);
    if (count != 0)
        memcpy(status.net, n, count * sizeof(n[0]));
    status.nNets = (uint8_t)count;
    status.netsTime = now;
    /* Into the history: the list's first one ends up first */
    for (unsigned i = count; i-- > 0;) {
        struct tetraHuntSeen s = {
            .when = now, .freq = n[i].freq, .mcc = n[i].mcc,
            .mnc = n[i].mnc, .la = n[i].la, .rssi = n[i].rssi,
        };
        tetraHunt_historyAdd(&history, &s);
    }
    pthread_mutex_unlock(&statusMutex);
}

unsigned tetraStatus_history(struct tetraHuntSeen *out)
{
    pthread_mutex_lock(&statusMutex);
    unsigned n = history.n;
    memcpy(out, history.e, n * sizeof(history.e[0]));
    pthread_mutex_unlock(&statusMutex);
    return n;
}

/* Written by the UI, read by the receiver */
static volatile uint8_t searchRequests;
static volatile uint8_t huntRequests;
/* What was asked for, taken by the receiver when it runs: a request older
 * than this is dropped at a (re)start of the receiver, ms */
#define HUNT_PENDING_MS 8000
static volatile uint8_t huntModeRequested;
static volatile uint32_t huntFrom, huntTo;
static volatile bool huntWaits;
static long long huntAskedAt;
static volatile uint8_t netRequests;
static volatile uint8_t netRequestedIndex;

void tetraStatus_requestHunt(uint8_t mode, uint32_t from, uint32_t to)
{
    /* The screen of the hunt shows this one, not how the last one ended */
    pthread_mutex_lock(&statusMutex);
    status.hunt.result = TETRA_STATUS_HUNT_NONE;
    status.huntAny = mode != TETRA_HUNT_AROUND;
    status.huntRange = mode == TETRA_HUNT_RANGE;
    huntAskedAt = getTick();
    pthread_mutex_unlock(&statusMutex);
    huntModeRequested = mode;
    huntFrom = from;
    huntTo = to;
    huntWaits = true;
    huntRequests++;
}

uint8_t tetraStatus_huntRequests(void)
{
    return huntRequests;
}

uint8_t tetraStatus_huntRequested(uint32_t *from, uint32_t *to)
{
    *from = huntFrom;
    *to = huntTo;
    return huntModeRequested;
}

bool tetraStatus_huntPending(void)
{
    pthread_mutex_lock(&statusMutex);
    bool recent = getTick() - huntAskedAt < HUNT_PENDING_MS;
    pthread_mutex_unlock(&statusMutex);
    return huntWaits && recent;
}

void tetraStatus_huntTaken(void)
{
    huntWaits = false;
}

void tetraStatus_requestNet(uint8_t index)
{
    netRequestedIndex = index;
    netRequests++;
}

uint8_t tetraStatus_netRequests(void)
{
    return netRequests;
}

uint8_t tetraStatus_netRequested(void)
{
    return netRequestedIndex;
}

static volatile uint8_t huntStopRequests;
static volatile uint8_t cellRequests;
static volatile uint32_t cellRequestedHz;
static volatile bool cellWaits;
static long long cellAskedAt;

void tetraStatus_requestHuntStop(void)
{
    huntWaits = false;
    huntStopRequests++;
}

uint8_t tetraStatus_huntStopRequests(void)
{
    return huntStopRequests;
}

void tetraStatus_requestCell(uint32_t hz)
{
    pthread_mutex_lock(&statusMutex);
    cellAskedAt = getTick();
    pthread_mutex_unlock(&statusMutex);
    cellRequestedHz = hz;
    cellWaits = true;
    cellRequests++;
}

uint8_t tetraStatus_cellRequests(void)
{
    return cellRequests;
}

uint32_t tetraStatus_cellRequested(void)
{
    return cellRequestedHz;
}

bool tetraStatus_cellPending(void)
{
    pthread_mutex_lock(&statusMutex);
    bool recent = getTick() - cellAskedAt < HUNT_PENDING_MS;
    pthread_mutex_unlock(&statusMutex);
    return cellWaits && recent;
}

void tetraStatus_cellTaken(void)
{
    cellWaits = false;
}

void tetraStatus_requestSearch(void)
{
    searchRequests++;
}

uint8_t tetraStatus_searchRequests(void)
{
    return searchRequests;
}

static volatile uint8_t skipRequests;

void tetraStatus_requestSkip(void)
{
    skipRequests++;
}

uint8_t tetraStatus_skipRequests(void)
{
    return skipRequests;
}

bool tetraStatus_sync(void)
{
    pthread_mutex_lock(&statusMutex);
    bool sync = status.sync;
    pthread_mutex_unlock(&statusMutex);
    return sync;
}

bool tetraStatus_alarmCall(void)
{
    pthread_mutex_lock(&statusMutex);
    bool alarm = status.call && status.callAlarm;
    pthread_mutex_unlock(&statusMutex);
    return alarm;
}

uint32_t tetraStatus_cellFreq(void)
{
    pthread_mutex_lock(&statusMutex);
    uint32_t freq = (status.sync && status.sysinfo) ? status.dlFreq : 0;
    pthread_mutex_unlock(&statusMutex);
    return freq;
}
