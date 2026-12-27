/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/fm_data.h"
#include "hwconfig.h"

#ifdef CONFIG_FM_DATA
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "core/lows_restore.h"
#include "interfaces/delays.h"
#include "interfaces/radio.h"
#ifdef CONFIG_REPLAY_COMPACT
#include "core/replay.h"
#include "rtx/rtx.h"
#endif
#ifdef CONFIG_FM_VSC_TAP
#include "core/vsc.h"
#endif

#ifdef CONFIG_ACARS
#include "rtx/rtx.h"
#endif

#define IN_RATE (AFSK_RATE * AFSK_DOWN)
#define HALF_SAMPLES (IN_RATE * 30 / 1000)

/* From an alert, the speaker is on until its end, or this long */
#define ALERT_PLAY_MS (5 * 60 * 1000)

/* A call sign is shown this long after it was heard */
#define CALL_SIGN_MS (60 * 1000)

#ifdef CONFIG_MODE_SECTION
#define FM_RAM CONFIG_MODE_SECTION("fm")
#else
#define FM_RAM
#endif

/*
 * In the RAM of the digital modes' receivers where they share it: there only
 * while FM is received, `kept` tells whether what is in it is still ours.
 */
static stream_sample_t samples[2 * HALF_SAMPLES] FM_RAM;
static union {
    struct same same;
    struct aprs aprs;
    struct {
        struct lowsRestore lows;
        struct pocsag pocsag;
    } pager;
#ifdef CONFIG_ACARS
    struct acars acars;
#endif
#ifdef CONFIG_MORSE_ID
    struct morse morse; /* While no screen wants data */
#endif
} receiver FM_RAM;
static union {
    struct {
        struct aprsPacket packet;
        long long at;
    } stations[FM_DATA_STATIONS];
    struct {
        struct pocsagPage page;
        uint16_t id;
        long long at;
    } pages[FM_DATA_PAGES];
} heard FM_RAM;
#define stations heard.stations
#define pages heard.pages
_Static_assert(FM_DATA_PAGES <= FM_DATA_STATIONS, "order[] is for both");
#ifdef CONFIG_ACARS
/* Aircraft's messages in the same memory: protocols/ACARS/AcarsList.h */
#define aircraft ((struct acarsList *)&heard)
_Static_assert(sizeof(struct acarsNote) + ACARS_JOINED + 8 < sizeof(heard),
               "Room for the longest message");
#endif
static uint8_t order[FM_DATA_STATIONS] FM_RAM; /* The last one first */

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static bool kept;
static uint8_t count;
static uint8_t listed; /* FM_DATA_APRS or FM_DATA_PAGER: what is counted */
static uint16_t pageId;

static volatile uint8_t wanted, running;
static volatile bool quiet, paging;
static bool record, recording;
static volatile uint32_t news;
static pathId path = -1;
static streamId stream = -1;

#ifdef CONFIG_MORSE_ID
static bool morseOn;     /* Wanted by the mode */
static bool morsing;     /* Fed */
static uint32_t morseHz; /* What it is fed from */
static struct {
    char text[MORSE_ID_MAX];
    uint32_t hz;
    long long at;
} callSign;
#endif

static struct sameAlert alert;
static bool alerted, playing;

#ifdef CONFIG_FM_SSTV
static struct sstv *volatile sstv; /* In the memory of the calls kept */
#endif
static long long alertAt;

/* ---- For the UI ---- */

void fmData_want(enum fmData kind)
{
    wanted = (uint8_t)kind;
}

void fmData_setQuiet(bool on)
{
    quiet = on;
}

uint32_t fmData_news(void)
{
    return news;
}

bool fmData_alert(struct sameAlert *a, uint32_t *age)
{
    pthread_mutex_lock(&mutex);
    const uint32_t s = (uint32_t)((getTick() - alertAt) / 1000);
    if (alerted && s >= alert.minutes * 60u && !playing)
        alerted = false;
    const bool there = alerted;
    if (there) {
        *a = alert;
        if (age != NULL)
            *age = s;
    }
    pthread_mutex_unlock(&mutex);
    return there;
}

void fmData_dismiss(void)
{
    pthread_mutex_lock(&mutex);
    alerted = false;
    playing = false;
    pthread_mutex_unlock(&mutex);
}

bool fmData_station(uint8_t index, struct aprsPacket *packet, uint32_t *age)
{
    pthread_mutex_lock(&mutex);
    const bool there = kept && listed == FM_DATA_APRS && index < count;
    if (there) {
        *packet = stations[order[index]].packet;
        if (age != NULL)
            *age = (uint32_t)((getTick() - stations[order[index]].at) / 1000);
    }
    pthread_mutex_unlock(&mutex);
    return there;
}

uint8_t fmData_stations(void)
{
    pthread_mutex_lock(&mutex);
    const uint8_t n = (kept && listed == FM_DATA_APRS) ? count : 0;
    pthread_mutex_unlock(&mutex);
    return n;
}

bool fmData_page(uint8_t index, struct pocsagPage *page, uint32_t *age,
                 uint16_t *id)
{
    pthread_mutex_lock(&mutex);
    const bool there = kept && listed == FM_DATA_PAGER && index < count;
    if (there) {
        *page = pages[order[index]].page;
        if (age != NULL)
            *age = (uint32_t)((getTick() - pages[order[index]].at) / 1000);
        if (id != NULL)
            *id = pages[order[index]].id;
    }
    pthread_mutex_unlock(&mutex);
    return there;
}

bool fmData_paging(void)
{
    return paging && running == FM_DATA_PAGER;
}

#ifdef CONFIG_MORSE_ID
bool fmData_callSign(uint32_t hz, char *id)
{
    /* Without the lock: it ends with a zero whatever is being written */
    const bool there = callSign.text[0] != '\0' && callSign.hz == hz
                    && getTick() - callSign.at < CALL_SIGN_MS;
    if (there)
        strcpy(id, callSign.text);
    return there;
}

static void heardCallSign(const char *id)
{
    strcpy(callSign.text, id);
    callSign.hz = morseHz;
    callSign.at = getTick();
    news++;
}

/** The audio ends, or goes to something else: read what there is */
static void morseEnd(void)
{
    char id[MORSE_ID_MAX];
    if (morsing && morse_flush(&receiver.morse, id))
        heardCallSign(id);
    morsing = false;
}

/** At MORSE_RATE, from the ADC's */
static void morseReceive(const stream_sample_t *in, size_t n)
{
    const size_t down = IN_RATE / MORSE_RATE;
    if (!morsing)
        morse_init(&receiver.morse);
    morsing = true;

    char id[MORSE_ID_MAX];
    for (; n >= down; n -= down, in += down) {
        int32_t sum = 0;
        for (size_t k = 0; k < down; k++)
            sum += in[k];
        const int16_t mean = (int16_t)(sum / (int32_t)down);
        if (morse_feed(&receiver.morse, &mean, 1, id))
            heardCallSign(id);
    }
}

void fmData_morse(bool on, uint32_t hz)
{
    if (!on || hz != morseHz) {
        morseEnd();
        morseHz = hz;
    }
    morseOn = on;
}
#endif

/* ---- What is received ---- */

static void heardAlert(enum sameResult what, const struct sameAlert *a)
{
    pthread_mutex_lock(&mutex);
    if (what == SAME_ALERT) {
        alert = *a;
        alerted = true;
        alertAt = getTick();
        /* The weekly tests don't wake anyone */
        playing = !same_isTest(a->event);
    } else {
        playing = false;
    }
    pthread_mutex_unlock(&mutex);
    news++;
}

static void heardStation(const struct aprsPacket *p)
{
    pthread_mutex_lock(&mutex);
    uint8_t at = 0;
    while (at < count && strcmp(stations[order[at]].packet.call, p->call) != 0)
        at++;
    const bool known = at < count;
    if (!known && count < FM_DATA_STATIONS) {
        order[count] = count;
        count++;
    } else if (!known) {
        at = FM_DATA_STATIONS - 1; /* The oldest makes room */
    }

    const uint8_t slot = order[at];
    struct aprsPacket *to = &stations[slot].packet;
    const struct aprsPacket before = *to;
    *to = *p;
    if (known && !p->located && before.located) {
        /* A message or status: it is still where it was */
        to->located = true;
        to->latitude = before.latitude;
        to->longitude = before.longitude;
        memcpy(to->symbol, before.symbol, sizeof(to->symbol));
    }
    stations[slot].at = getTick();
    memmove(order + 1, order, at);
    order[0] = slot;
    pthread_mutex_unlock(&mutex);
    news++;
}

static void heardPage(const struct pocsagPage *p)
{
    pthread_mutex_lock(&mutex);
    uint8_t at = 0;
    for (; at < count; at++) {
        const struct pocsagPage *old = &pages[order[at]].page;
        if (old->address == p->address && old->function == p->function
            && strcmp(old->text, p->text) == 0)
            break;
    }
    const bool known = at < count;
    if (!known && count < FM_DATA_PAGES) {
        order[count] = count;
        count++;
    } else if (!known) {
        at = FM_DATA_PAGES - 1; /* The oldest makes room */
    }
    const uint8_t slot = order[at];
    if (!known) {
        if (++pageId == 0)
            pageId = 1;
        pages[slot].id = pageId;
    }
    pages[slot].page = *p;
    pages[slot].at = getTick();
    memmove(order + 1, order, at);
    order[0] = slot;
    pthread_mutex_unlock(&mutex);
    news++;
}

static void receivePages(const stream_sample_t *in, size_t n)
{
    struct lowsRestore *lows = &receiver.pager.lows;
    struct pocsagPage page;

    if (lowsRestore_measure(lows, in, n))
        return;
    for (size_t i = 0; i + 1 < n; i += IN_RATE / POCSAG_RATE) {
        const float x = lowsRestore_sample(lows, in[i])
                      + lowsRestore_sample(lows, in[i + 1]);
        if (pocsag_sample(&receiver.pager.pocsag, x * 0.5f, &page))
            heardPage(&page);
    }
    paging = pocsag_receiving(&receiver.pager.pocsag);
}

#ifdef CONFIG_FM_SSTV
const struct sstv *fmData_sstv(void)
{
    return sstv;
}

/** The calls kept make way for a picture */
static void takeMemory(void)
{
    const size_t pixels = SSTV_WIDTH * SSTV_ROWS * sizeof(uint16_t);
    size_t size = 0;
    if (sstv == NULL) {
        replay_setMode(OPMODE_NONE);
        struct sstv *const s = platform_replayMemory(OPMODE_FM, &size);
        if (s == NULL || size < sizeof(*s) + pixels)
            return;
        memset((void *)(s + 1), 0, pixels);
        sstv_init(s, (uint16_t *)(s + 1));
        sstv = s;
    }
}

static void giveMemory(void)
{
    if (sstv != NULL) {
        sstv = NULL;
        replay_setMode(OPMODE_FM);
    }
}
#endif

#ifdef CONFIG_ACARS
bool fmData_wantsAm(void)
{
    return wanted == FM_DATA_ACARS;
}

bool fmData_aircraft(uint8_t index, struct acarsNote *note, uint32_t *age,
                     size_t from, char *text, size_t size)
{
    pthread_mutex_lock(&mutex);
    const char *all;
    const struct acarsNote *n =
        (kept && listed == FM_DATA_ACARS)
            ? acarsList_get(aircraft, index, &all)
            : NULL;
    if (n != NULL) {
        *note = *n;
        if (age != NULL)
            *age = (uint32_t)(getTick() / 1000) - n->at;
        if (size > 0)
            snprintf(text, size, "%s", from < n->length ? all + from : "");
    }
    pthread_mutex_unlock(&mutex);
    return n != NULL;
}

bool fmData_acarsReceiving(void)
{
    return paging && running == FM_DATA_ACARS;
}

static void receiveAircraft(const stream_sample_t *in, size_t n)
{
    static const size_t down = IN_RATE / ACARS_RATE;
    struct acarsMessage m;
    for (size_t i = 0; i + down <= n; i += down) {
        int32_t sum = 0;
        for (size_t k = 0; k < down; k++)
            sum += in[i + k];
        if (!acars_sample(&receiver.acars, (float)sum * 0.2f, &m))
            continue;
        const uint32_t hz = rtx_getCurrentStatus().rxFrequency;
        const int16_t rssi = (int16_t)rtx_getRssi();
        pthread_mutex_lock(&mutex);
        acarsList_add(aircraft, &m, hz, rssi, (uint32_t)(getTick() / 1000));
        pthread_mutex_unlock(&mutex);
        news++;
    }
    paging = acars_receiving(&receiver.acars);
}
#endif

static void receive(const stream_sample_t *in, size_t n)
{
#ifdef CONFIG_ACARS
    if (running == FM_DATA_ACARS) {
        receiveAircraft(in, n);
        return;
    }
#endif
    if (running == FM_DATA_PAGER) {
        receivePages(in, n);
        return;
    }
    for (size_t i = 0; i + AFSK_DOWN <= n; i += AFSK_DOWN) {
        int32_t sum = 0;
        for (int k = 0; k < AFSK_DOWN; k++)
            sum += in[i + k];
        const float x = (float)sum * (1.0f / AFSK_DOWN);
        if (running == FM_DATA_SAME) {
            struct sameAlert a;
            const enum sameResult r = same_sample(&receiver.same, x, &a);
            if (r != SAME_NONE)
                heardAlert(r, &a);
#ifdef CONFIG_FM_SSTV
        } else if (running == FM_DATA_SSTV) {
            if (sstv != NULL && sstv_sample(sstv, x))
                news++;
#endif
        } else {
            struct aprsPacket p;
            if (aprs_sample(&receiver.aprs, x, &p))
                heardStation(&p);
        }
    }
}

#ifdef CONFIG_FM_VSC_TAP
static struct vsc speech FM_RAM;
static bool judging, spoken;

static void judge(const stream_sample_t *in, size_t n)
{
    const size_t down = IN_RATE / VSC_RATE;
    for (; n >= down; n -= down, in += down) {
        int32_t sum = 0;
        for (size_t k = 0; k < down; k++)
            sum += in[k];
        const int16_t mean = (int16_t)(sum / (int32_t)down);
        spoken = vsc_feed(&speech, &mean, 1);
    }
}

bool fmData_speech(bool on)
{
    if (!on) {
        judging = false;
        return true;
    }
    if (!judging) {
        vsc_init(&speech);
        judging = true;
        spoken = false;
    }
    return spoken;
}

bool fmData_waitsForSpeech(void)
{
    return judging && !spoken;
}
#else
#define judging false
#endif

#ifdef CONFIG_REPLAY_COMPACT
/** To 8 kHz, without the ADC's resting level */
static void keep(const stream_sample_t *in, size_t n)
{
    static int32_t rest; /* 1/1024 */
    static int16_t out[REPLAY_BLOCK] FM_RAM;
    const size_t down = IN_RATE / REPLAY_RATE;
    if (n != REPLAY_BLOCK * down)
        return;
    for (size_t i = 0; i < REPLAY_BLOCK; i++, in += down) {
        int32_t sum = 0;
        for (size_t k = 0; k < down; k++)
            sum += in[k];
        sum = sum / (int32_t)down;
        rest += sum - rest / 1024;
        sum -= rest / 1024;
        out[i] = (int16_t)(sum > INT16_MAX   ? INT16_MAX
                           : sum < INT16_MIN ? INT16_MIN
                                             : sum);
    }
    replay_record(OPMODE_FM, out, REPLAY_BLOCK);
}
#endif

/* ---- For OpMode_FM ---- */

static void halt(void)
{
    if (stream >= 0)
        audioStream_terminate(stream);
    if (path >= 0)
        audioPath_release(path);
    stream = -1;
    path = -1;
    running = FM_DATA_NONE;
}

static bool start(uint8_t kind)
{
    path = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_RX);
    if (path < 0)
        return false;
    pthread_mutex_lock(&mutex);
    if (!kept) {
        count = 0;
        listed = FM_DATA_NONE; /* The memory has been another's */
    }
    if ((kind == FM_DATA_APRS || kind == FM_DATA_PAGER
         || kind == FM_DATA_ACARS)
        && listed != kind) {
        listed = kind;
        count = 0;
#ifdef CONFIG_ACARS
        if (kind == FM_DATA_ACARS)
            acarsList_init(aircraft, sizeof(heard));
#endif
    }
    kept = true;
    pthread_mutex_unlock(&mutex);
    if (kind == FM_DATA_SAME)
        same_init(&receiver.same);
    else if (kind == FM_DATA_APRS)
        aprs_init(&receiver.aprs);
    else if (kind == FM_DATA_PAGER) {
        memset(&receiver.pager.lows, 0, sizeof(receiver.pager.lows));
        pocsag_init(&receiver.pager.pocsag);
        paging = false;
    }
#ifdef CONFIG_ACARS
    else if (kind == FM_DATA_ACARS) {
        acars_init(&receiver.acars);
        paging = false;
    }
#endif
#ifdef CONFIG_FM_SSTV
    else if (kind == FM_DATA_SSTV)
        takeMemory();
#endif
    stream = audioStream_start(path, samples, 2 * HALF_SAMPLES, IN_RATE,
                               STREAM_INPUT | BUF_CIRC_DOUBLE);
    running = kind;
    if (stream < 0)
        halt();
    return stream >= 0;
}

bool fmData_run(bool off)
{
    const uint8_t kind = off ? FM_DATA_NONE : wanted;
    const bool rec = record && !off;
    if (kind != running)
        halt();
#ifdef CONFIG_FM_SSTV
    if (wanted != FM_DATA_SSTV)
        giveMemory();
#endif
    const bool judged = judging && !off;
#ifdef CONFIG_MORSE_ID
    const bool listen = morseOn && !off && kind == FM_DATA_NONE;
    if (!listen)
        morseEnd();
#else
    const bool listen = false;
#endif
    if ((kind == FM_DATA_NONE && !rec && !judged && !listen)
        || (stream < 0 && !start(kind))) {
        halt();
        return false;
    }
    const dataBlock_t block = inputStream_getData(stream);
    if (block.data == NULL)
        return false;
    if (kind != FM_DATA_NONE)
        receive(block.data, block.len);
#ifdef CONFIG_MORSE_ID
    if (listen)
        morseReceive(block.data, block.len);
#endif
#ifdef CONFIG_FM_VSC_TAP
    if (judged)
        judge(block.data, block.len);
#endif
#ifdef CONFIG_REPLAY_COMPACT
    /* Not the half that was coming in as the squelch opened */
    if (rec && recording)
        keep(block.data, block.len);
    recording = rec;
#endif
    return true;
}

bool fmData_running(void)
{
    return stream >= 0;
}

_Static_assert(FM_DATA_BUFFER == 2 * HALF_SAMPLES, "fmData_buffer()");
int16_t *fmData_buffer(void)
{
    return samples;
}

void fmData_record(bool on)
{
    record = on;
}

void fmData_stop(void)
{
#ifdef CONFIG_MORSE_ID
    morseEnd();
    morseOn = false;
#endif
    halt();
#ifdef CONFIG_FM_SSTV
    sstv = NULL; /* The next mode has it: replay_setMode() */
#endif
    pthread_mutex_lock(&mutex);
    kept = false;
    pthread_mutex_unlock(&mutex);
}

bool fmData_silent(void)
{
    if (wanted == FM_DATA_NONE || !quiet)
        return false;
    if (playing && getTick() - alertAt > ALERT_PLAY_MS)
        playing = false;
    return !playing;
}
#endif
