/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/replay.h"

#ifdef CONFIG_REPLAY_COMPACT
#include <pthread.h>
#include <string.h>
#include "core/audio_codec.h"
#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "interfaces/delays.h"
#include "rtx/rtx.h"
#include "kernel.h"

/*
 * What is kept is a ring of units of one size, which the mode sets: a block
 * of samples in FM and TETRA, else a voice coder's frame after its kind.
 */
struct adpcmBlock {
    int16_t last;  /* The sample before it */
    uint8_t index; /* The step's, before it */
    uint8_t spare;
    uint8_t codes[REPLAY_BLOCK / 2];
};
#define ADPCM_MS (REPLAY_BLOCK * 1000 / REPLAY_RATE)
#define FRAME_MS 20
#define CODEC2_BYTES 8

/* Untouched unless platform_replayMemory() gave some: it is only then there */
#define LARGE __attribute__((section(CONFIG_REPLAY_SECTION)))
#define PLAYER __attribute__((section(CONFIG_REPLAY_PLAYER_SECTION)))

static struct {
    struct replayTag tag;
    uint32_t start; /* Its first unit */
    long long at;
} calls[REPLAY_TRANSMISSIONS] LARGE;
static struct replayTag currentTag LARGE; /* For the next transmission */
static struct replayStatus status;

/* The player's, of the modes that DmrSpeech.c doesn't play */
#define PLAYER_STACK 2048
static uint64_t playerStack[PLAYER_STACK / 8] PLAYER;
static stream_sample_t playerBuf[2 * REPLAY_BLOCK] PLAYER;

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static uint8_t *ring; /* NULL: nothing can be kept */
static uint32_t units; /* That fit in it */
static uint32_t written; /* Units since the mode started */
static long long lastTime;
static uint8_t ringMode, unitBytes, unitMs;
static uint8_t last; /* Transmissions since, up to twice what are kept */
static bool recording, splitNext;

static volatile uint8_t wantIndex; /* 0: stop */
static volatile uint8_t wantSeq;

/* What is played: on the thread that does */
static uint32_t playPos, playEnd, playFrom;
static uint8_t playSeq;

static pthread_t player;
static bool playerMade;           /* To be joined */
static volatile bool playerAlive; /* It takes what is asked for */

static bool isCoded(uint8_t mode)
{
    return mode != OPMODE_FM && mode != OPMODE_TETRA;
}

static uint8_t *unitAt(uint32_t n)
{
    return ring + (n % units) * unitBytes;
}

/* ---- What is kept (mutex held) ---- */

/** A transmission's units, 1 the last; false if not kept */
static bool span(unsigned index, uint32_t *from, uint32_t *to)
{
    if (ring == NULL || index == 0 || index > last
        || index > REPLAY_TRANSMISSIONS)
        return false;
    const unsigned k = last - index;
    *from = calls[k % REPLAY_TRANSMISSIONS].start;
    *to = (index == 1) ? written : calls[(k + 1) % REPLAY_TRANSMISSIONS].start;
    /* Its start may have been written over: what is left */
    if (written - *from > units)
        *from = written - units;
    return *to > *from;
}

static uint8_t kept(void)
{
    uint8_t n = 0;
    uint32_t from, to;
    while (n < REPLAY_TRANSMISSIONS && span(n + 1, &from, &to))
        n++;
    return n;
}

/** The place for the next unit, of a new transmission if it is time */
static uint8_t *newUnit(void)
{
    const long long now = getTick();
    if (!recording || now - lastTime > REPLAY_GAP_MS || splitNext) {
        uint32_t from, to;
        const bool shortLast = span(1, &from, &to)
                            && (to - from) * unitMs * (REPLAY_RATE / 1000)
                                   < REPLAY_MIN_SAMPLES;
        if (shortLast)
            written = from; /* A squelch tail, a click: written over */
        else if (++last == 2 * REPLAY_TRANSMISSIONS)
            last = REPLAY_TRANSMISSIONS;
        const unsigned k = (last - 1) % REPLAY_TRANSMISSIONS;
        memset(&calls[k].tag, 0, sizeof(calls[k].tag));
        calls[k].tag.mode = ringMode;
        if (currentTag.mode == ringMode)
            calls[k].tag = currentTag;
        calls[k].start = written;
        calls[k].at = now;
        recording = true;
        splitNext = false;
    }
    lastTime = now;
    return unitAt(written++);
}

/* ---- 4 bits a sample: IMA ADPCM ---- */

static const int8_t indexStep[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
static const int16_t steps[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,
    19,    21,    23,    25,    28,    31,    34,    37,    41,    45,
    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
    130,   143,   157,   173,   190,   209,   230,   253,   279,   307,
    337,   371,   408,   449,   494,   544,   598,   658,   724,   796,
    876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
    2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,
    5894,  6484,  7132,  7845,  8630,  9493,  10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};

struct adpcm {
    int32_t last;
    int index;
};
static struct adpcm coder;

/** Go on by a code: the sample it stands for */
static int16_t adpcmStep(struct adpcm *a, unsigned code)
{
    const int32_t step = steps[a->index];
    int32_t d = step >> 3;
    if (code & 4)
        d += step;
    if (code & 2)
        d += step >> 1;
    if (code & 1)
        d += step >> 2;
    a->last += (code & 8) ? -d : d;
    if (a->last > INT16_MAX)
        a->last = INT16_MAX;
    if (a->last < INT16_MIN)
        a->last = INT16_MIN;
    a->index += indexStep[code & 7];
    if (a->index < 0)
        a->index = 0;
    if (a->index > 88)
        a->index = 88;
    return (int16_t)a->last;
}

static unsigned adpcmCode(struct adpcm *a, int16_t sample)
{
    int32_t step = steps[a->index];
    int32_t d = sample - a->last;
    unsigned code = 0;
    if (d < 0) {
        code = 8;
        d = -d;
    }
    for (unsigned bit = 4; bit != 0; bit >>= 1, step >>= 1) {
        if (d >= step) {
            code |= bit;
            d -= step;
        }
    }
    adpcmStep(a, code);
    return code;
}

/* ---- Recording ---- */

void replay_setMode(uint8_t mode)
{
    /* The player may be in the memory that is taken away: nothing to play
     * from now on, and wait for it */
    pthread_mutex_lock(&mutex);
    ring = NULL;
    wantIndex = 0;
    wantSeq++;
    pthread_mutex_unlock(&mutex);
    if (playerMade)
        pthread_join(player, NULL);
    playerMade = false;
#ifdef CONFIG_M17
    codec_halt(); /* As M17's decoder */
#endif

    size_t size = 0;
    pthread_mutex_lock(&mutex);
    ring = platform_replayMemory(mode, &size);
    ringMode = mode;
    unitBytes = !isCoded(mode)       ? sizeof(struct adpcmBlock)
              : (mode == OPMODE_M17) ? 1 + CODEC2_BYTES
              /* Some of their speech is IMBE */
              : (mode == OPMODE_P25 || mode == OPMODE_NXDN
                 || mode == OPMODE_YSF)
                  ? 1 + REPLAY_FRAME_BYTES
                  : 1 + 7;
    unitMs = isCoded(mode) ? FRAME_MS : ADPCM_MS;
    units = size / unitBytes;
    written = 0;
    last = 0;
    recording = false;
    splitNext = false;
    if (ring != NULL)
        memset(&currentTag, 0, sizeof(currentTag));
    memset(&status, 0, sizeof(status));
    memset(&coder, 0, sizeof(coder));
    pthread_mutex_unlock(&mutex);
}

bool replay_possible(void)
{
    return ring != NULL;
}

void replay_record(uint8_t mode, const int16_t *pcm, size_t n)
{
    pthread_mutex_lock(&mutex);
    if (ring != NULL && mode == ringMode && !isCoded(mode)
        && n == REPLAY_BLOCK) {
        struct adpcmBlock *b = (struct adpcmBlock *)newUnit();
        b->last = (int16_t)coder.last;
        b->index = (uint8_t)coder.index;
        for (size_t i = 0; i < REPLAY_BLOCK; i += 2) {
            const unsigned low = adpcmCode(&coder, pcm[i]);
            b->codes[i / 2] =
                (uint8_t)(low | (adpcmCode(&coder, pcm[i + 1]) << 4));
        }
        status.count = kept();
    }
    pthread_mutex_unlock(&mutex);
}

void replay_frame(uint8_t mode, enum replayKind kind, const uint8_t *bytes)
{
    pthread_mutex_lock(&mutex);
    if (ring != NULL && mode == ringMode && isCoded(mode)) {
        uint8_t *u = newUnit();
        u[0] = (uint8_t)kind;
        if (kind != REPLAY_SILENCE) {
            const size_t n = (kind == REPLAY_IMBE)     ? 11
                           : (kind == REPLAY_CODEC2) ? CODEC2_BYTES
                                                     : 7;
            if (n < unitBytes)
                memcpy(u + 1, bytes, n);
            else
                u[0] = REPLAY_SILENCE;
        }
        status.count = kept();
    }
    pthread_mutex_unlock(&mutex);
}

void replay_setTag(const struct replayTag *tag)
{
    pthread_mutex_lock(&mutex);
    if (ring != NULL) {
        currentTag = *tag;
        /* What is being recorded is this one; or if it named someone else,
         * the next is */
        if (recording && getTick() - lastTime <= REPLAY_GAP_MS
            && ringMode == tag->mode) {
            struct replayTag *now =
                &calls[(last - 1) % REPLAY_TRANSMISSIONS].tag;
            if (now->ids && tag->ids
                && (now->src != tag->src || now->dst != tag->dst))
                splitNext = true;
            else
                *now = *tag;
        }
    }
    pthread_mutex_unlock(&mutex);
}

/* ---- Playing: on the player's thread, or DmrSpeech.c's ---- */

bool replay_asked(void)
{
    return wantIndex != 0;
}

bool replay_begin(void)
{
    pthread_mutex_lock(&mutex);
    playSeq = wantSeq;
    const uint8_t index = wantIndex;
    const bool ok = span(index, &playPos, &playEnd);
    if (ok) {
        playFrom = playPos;
        status.index = index;
        status.length = (uint16_t)((playEnd - playPos) * unitMs / 1000);
        status.played = 0;
        status.playing = true;
    } else {
        wantIndex = 0;
    }
    pthread_mutex_unlock(&mutex);
    return ok;
}

/** The next unit. @return false at the end, or once stopped or replaced */
static bool nextUnit(void *to)
{
    pthread_mutex_lock(&mutex);
    const bool ok = ring != NULL && wantSeq == playSeq && wantIndex != 0
                 && playPos < playEnd && written - playPos <= units;
    if (ok) {
        memcpy(to, unitAt(playPos++), unitBytes);
        status.played = (uint16_t)((playPos - playFrom) * unitMs / 1000);
    }
    pthread_mutex_unlock(&mutex);
    return ok;
}

bool replay_next(enum replayKind *kind, uint8_t bytes[REPLAY_FRAME_BYTES])
{
    uint8_t u[1 + REPLAY_FRAME_BYTES] = { 0 };
    if (!nextUnit(u))
        return false;
    *kind = (enum replayKind)u[0];
    memcpy(bytes, u + 1, REPLAY_FRAME_BYTES);
    return true;
}

void replay_end(void)
{
    pthread_mutex_lock(&mutex);
    status.playing = false;
    if (wantSeq == playSeq)
        wantIndex = 0;
    pthread_mutex_unlock(&mutex);
}

/** FM's and TETRA's, to the end */
static void playSamples(pathId path)
{
    struct adpcmBlock b;
    memset(playerBuf, 0, sizeof(playerBuf));
    const streamId stream =
        audioStream_start(path, playerBuf, 2 * REPLAY_BLOCK, REPLAY_RATE,
                          STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (stream < 0)
        return;
    outputStream_sync(stream, false);
    while (audioPath_getStatus(path) == PATH_OPEN && nextUnit(&b)) {
        stream_sample_t *out = outputStream_getIdleBuffer(stream);
        if (out == NULL)
            break;
        struct adpcm a = { b.last, b.index };
        for (size_t i = 0; i < REPLAY_BLOCK; i += 2) {
            out[i] = adpcmStep(&a, b.codes[i / 2] & 15);
            out[i + 1] = adpcmStep(&a, b.codes[i / 2] >> 4);
        }
        outputStream_sync(stream, true);
    }
    audioStream_stop(stream);
}

#ifdef CONFIG_M17
/** M17's, through Codec2's own thread */
static void playCodec2(pathId path)
{
    uint8_t u[1 + CODEC2_BYTES];
    if (!codec_startDecode(path))
        return;
    while (nextUnit(u)) {
        while (codec_pushFrame(u + 1, false) < 0) {
            if (!codec_running())
                return;
            sleepFor(0, 5);
        }
    }
    if (wantIndex != 0 && wantSeq == playSeq)
        sleepFor(0, 5 * FRAME_MS); /* What it still has to say */
    codec_stop(path);
}
#endif

static void *playerMain(void *arg)
{
    (void)arg;
    for (;;) {
        pthread_mutex_lock(&mutex);
        if (wantIndex == 0) {
            playerAlive = false;
            pthread_mutex_unlock(&mutex);
            return NULL;
        }
        pthread_mutex_unlock(&mutex);
        if (!replay_begin())
            continue;
        /* Over what is received, which is only shown meanwhile */
        const pathId path =
            audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_PROMPT);
        if (audioPath_getStatus(path) == PATH_OPEN) {
#ifdef CONFIG_M17
            if (ringMode == OPMODE_M17)
                playCodec2(path);
            else
#endif
                playSamples(path);
        }
        audioPath_release(path);
        replay_end();
    }
}

/* ---- For the UI ---- */

/** Ask for one, and see to it that someone plays it */
static void ask(uint8_t index)
{
    pthread_mutex_lock(&mutex);
    if (ring == NULL || index == 0 || index > kept()) {
        pthread_mutex_unlock(&mutex);
        return;
    }
    wantIndex = index;
    wantSeq++;
    const bool own = !isCoded(ringMode) || ringMode == OPMODE_M17;
    if (own && !playerAlive) {
        if (playerMade)
            pthread_join(player, NULL); /* It has only to return */
        pthread_attr_t attr;
        struct sched_param first = { .sched_priority = KERNEL_PRIO_SPEECH };
        pthread_attr_init(&attr);
        pthread_attr_setstack(&attr, playerStack, sizeof(playerStack));
        pthread_attr_setschedparam(&attr, &first);
        playerAlive = true;
        playerMade = pthread_create(&player, &attr, playerMain, NULL) == 0;
        if (!playerMade) {
            playerAlive = false;
            wantIndex = 0;
        }
    }
    pthread_mutex_unlock(&mutex);
}

void replay_play(void)
{
    /* Playing: the one before; else the last */
    uint8_t index = 1;
    if (status.playing)
        index = (status.index < status.count) ? status.index + 1
                                              : status.index;
    ask(index);
}

void replay_playIndex(uint8_t index)
{
    ask(index);
}

bool replay_info(uint8_t index, struct replayInfo *out)
{
    uint32_t from, to;

    pthread_mutex_lock(&mutex);
    const bool ok = span(index, &from, &to);
    if (ok) {
        const unsigned k = (last - index) % REPLAY_TRANSMISSIONS;
        out->tag = calls[k].tag;
        out->start = calls[k].at;
        out->seconds = (uint16_t)(((to - from) * unitMs + 999) / 1000);
        out->whole = (from == calls[k].start);
    }
    pthread_mutex_unlock(&mutex);
    return ok;
}

void replay_stop(void)
{
    pthread_mutex_lock(&mutex);
    wantIndex = 0;
    wantSeq++;
    pthread_mutex_unlock(&mutex);
}

void replay_get(struct replayStatus *out)
{
    pthread_mutex_lock(&mutex);
    *out = status;
    pthread_mutex_unlock(&mutex);
}

#endif /* CONFIG_REPLAY_COMPACT */
