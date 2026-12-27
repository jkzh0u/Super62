/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include "protocols/TETRA/TetraSpeech.h"

#ifdef CONFIG_TETRA_SPEECH

#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <openacelp.h>
#include <tetra/tetra.h>
#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#include "core/replay.h"
#include "core/voicePrompts.h"
#include "protocols/TETRA/TetraCallRec.h"
#include "protocols/TETRA/TetraIds.h"
#include "protocols/TETRA/TetraStatus.h"
#ifdef CONFIG_TETRA_LOG
#include "protocols/TETRA/TetraLog.h"
#endif
#ifdef __ZEPHYR__
#include <malloc.h>
#endif

#define QUEUE_FRAMES 16     /* 480 ms */
#define PREBUFFER_FRAMES 5  /* 150 ms: frame 18 leaves a 113 ms gap */
#define SILENCE_FRAMES 34   /* About one second of 30 ms frames */
#define ALERT_FRAMES 30     /* Three beeps of 150 ms, 150 ms apart */
#define ALERT_LEVEL 6000    /* Peak of the alert tone */
#ifdef CONFIG_STATIC_STACKS
#define THREAD_STACK 2560 /* 1.7 KB used, measured in simulation */
#else
#define THREAD_STACK 4096
#endif
#define FOLLOW_HOLD_MS 1000 /* Keep following a timeslot this long */

struct frame {
    uint8_t bits[OA_FRAME_BITS];
    uint8_t bfi;
};

/* Queue from the rtx thread (libtetra callback) to the playback thread */
static pthread_mutex_t queueMutex = PTHREAD_MUTEX_INITIALIZER;
static struct frame queue[QUEUE_FRAMES];
static unsigned queueHead;
static unsigned queueCount;

static struct tetra_speech_ws channelWs; /* rtx thread only */
static volatile uint32_t statFrames;     /* Speech frames decoded */
static volatile uint32_t statBad;        /* Of which failed the CRC (BFI) */
static volatile uint32_t statOtherTs;    /* Slots ignored: other timeslot */
/* Playback statistics, playback thread only */
static volatile uint32_t playFrames;   /* Frames played */
static volatile uint32_t playBursts;   /* Playback bursts begun */
static volatile uint32_t playStreams;  /* Output streams started and synced */
static volatile uint32_t playBusy;     /* Speaker path refused */
static volatile uint32_t playNoStream; /* Output stream did not start */
static volatile uint32_t playNoBuffer; /* No output buffer: burst cut */
static uint8_t followTn;               /* rtx thread only, 0 = none */
static long long followLast;           /* rtx thread only, ms */
#ifdef CONFIG_VP_SPEEX
/*
 * The voice prompts are spoken by this thread, in any mode, over what is
 * received.
 */
static volatile bool promptAsked;
static volatile bool promptBusy; /* Until the thread is done with it */
static pathId promptPath;
#endif
#ifdef CONFIG_VP_SPEEX
/* Playback thread only: speech, or a voice prompt */
static union {
    oa_dec_t speech;
    uint64_t prompt[VP_DECODER_SIZE / 8];
} decoders;
#define decoder decoders.speech
#else
static oa_dec_t decoder;               /* Playback thread only */
#endif
static stream_sample_t pcm[2 * OA_FRAME_SAMPLES];

static pthread_t thread;
static pthread_attr_t attr;
#ifdef __ZEPHYR__
/*
 * The playback thread's stack: from the heap (SRAM, faster), else this one.
 * With the heap short, malloc() failed and the thread was not started: calls
 * decoded and shown without a sound (0.8.4 beta).
 */
#ifdef CONFIG_TETRA_SPEECH_SECTION
static uint64_t spareStack[THREAD_STACK / 8]
    __attribute__((section(CONFIG_TETRA_SPEECH_SECTION)));
#else
static uint64_t spareStack[THREAD_STACK / 8];
#endif
static void *heapStack;
#endif
static volatile bool running;
static volatile bool stopRequest;
static volatile uint8_t alertFrames; /* Alert frames left to play */
static volatile bool playing;        /* Speech on the speaker */
static unsigned alertPhase;          /* Playback thread only */

/* One period of 1 kHz at 8 kHz, scaled to +-1000 */
static const int16_t alertWave[8] = { 0, 707, 1000, 707, 0, -707, -1000, -707 };

/**
 * Mix the next frame of the alert, if one is playing, into a frame.
 *
 * @return true if a frame of the alert was mixed.
 */
static bool mixAlert(stream_sample_t *out)
{
    uint8_t left = alertFrames;

    if (left == 0)
        return false;

    /* On for 5 frames, off for 5 */
    bool on = ((ALERT_FRAMES - left) / 5) % 2 == 0;
    for (unsigned i = 0; on && i < OA_FRAME_SAMPLES; i++) {
        int32_t v = out[i] + alertWave[alertPhase++ % 8] * ALERT_LEVEL / 1000;
        out[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
    }
    alertFrames = left - 1;
    return true;
}

static unsigned queued(void)
{
    pthread_mutex_lock(&queueMutex);
    unsigned n = queueCount;
    pthread_mutex_unlock(&queueMutex);
    return n;
}

static bool pop(struct frame *f)
{
    bool ok = false;
    pthread_mutex_lock(&queueMutex);
    if (queueCount > 0) {
        *f = queue[queueHead];
        queueHead = (queueHead + 1) % QUEUE_FRAMES;
        queueCount--;
        ok = true;
    }
    pthread_mutex_unlock(&queueMutex);
    return ok;
}

/**
 * Play queued speech until a second of silence, then release the speaker.
 */
#ifdef CONFIG_REPLAY
static bool tagged; /* This playback has been named */

/**
 * The call speaking, for the call history: told to the replay when its
 * talkgroup or talker changes. From the playback thread only.
 */
static void tagCall(void)
{
    static uint32_t lastDst, lastTalker;
    uint16_t callId, la;
    uint32_t dst, talker;
    bool group;

    if (!tetraStatus_callNow(&callId, &dst, &talker, &group, &la))
        return;
    if (tagged && dst == lastDst && talker == lastTalker)
        return;
    tagged = true;
    lastDst = dst;
    lastTalker = talker;

    struct replayTag tag;
    memset(&tag, 0, sizeof(tag));
    tag.mode = OPMODE_TETRA;
    tag.hz = tetraStatus_cellFreq();
    const char *place = tetraIds_laName(la);
    if (place != NULL)
        strncpy(tag.channel, place, sizeof(tag.channel) - 1);
    tag.ids = (dst != 0) || (talker != 0);
    tag.group = group;
    tag.src = talker;
    tag.dst = dst;
    replay_setTag(&tag);
}
#endif

static void playBurst(void)
{
    playBursts++;
    /*
     * An alarm call goes over a replay or saved call playing (above their
     * PRIO_PROMPT); other calls wait for them
     */
    enum AudioPriority prio = tetraStatus_alarmCall() ? PRIO_TX : PRIO_RX;
    pathId path = audioPath_request(SOURCE_MCU, SINK_SPK, prio);
    if (audioPath_getStatus(path) != PATH_OPEN) {
        /*
         * The speaker is taken (a replay or a saved call playing): the
         * speech is let go, not kept to play late when it is free again
         */
        playBusy++;
        audioPath_release(path);
        struct frame f;
        while (pop(&f))
            ;
        sleepFor(0, 100);
        return;
    }

    memset(pcm, 0, sizeof(pcm));
    streamId stream = audioStream_start(path, pcm, 2 * OA_FRAME_SAMPLES, 8000,
                                        STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (stream < 0) {
        playNoStream++;
        audioPath_release(path);
        sleepFor(0, 100);
        return;
    }

    oa_dec_init(&decoder, &oa_tables_tetra);
    outputStream_sync(stream, false);
    playStreams++;
    /* The green LED on top: lit while speech plays, as for an open squelch
     * in FM */
    platform_ledOn(GREEN);
    playing = true;

    unsigned silence = 0;
    while (!stopRequest && silence < SILENCE_FRAMES
#ifdef CONFIG_VP_SPEEX
           && !promptAsked
#endif
           && audioPath_getStatus(path) == PATH_OPEN) {
        stream_sample_t *out = outputStream_getIdleBuffer(stream);
        if (out == NULL) {
            playNoBuffer++;
            break;
        }

        struct frame f;
        if (pop(&f)) {
            oa_dec_frame(&decoder, f.bits, f.bfi, out);
#ifdef CONFIG_REPLAY
            /* The speech, before any alert is mixed in */
            tagCall();
            replay_record(OPMODE_TETRA, out, OA_FRAME_SAMPLES);
#endif
            playFrames++;
            silence = 0;
        } else {
            memset(out, 0, OA_FRAME_SAMPLES * sizeof(*out));
            silence++;
        }
        if (mixAlert(out))
            silence = 0;
        outputStream_sync(stream, true);
    }

    playing = false;
    audioStream_stop(stream);
    audioPath_release(path);
    platform_ledOff(GREEN);
}

#ifdef CONFIG_VP_SPEEX
/** Let go of what is received, which waits for no one */
static void letGo(void)
{
    struct frame f;
    while (pop(&f))
        ;
}

static void playPrompt(void)
{
    memset(pcm, 0, sizeof(pcm));
    const streamId stream =
        audioPath_getStatus(promptPath) != PATH_OPEN ?
            -1 :
            audioStream_start(promptPath, pcm, 2 * VP_FRAME_SAMPLES, 8000,
                              STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (stream >= 0) {
        vp_startFrames(decoders.prompt);
        outputStream_sync(stream, false);
        /* Both halves of the buffer silent at the end: all of it is heard */
        unsigned after = 0;
        while (promptAsked && after < 3
               && audioPath_getStatus(promptPath) == PATH_OPEN) {
            stream_sample_t *out = outputStream_getIdleBuffer(stream);
            if (out == NULL)
                break;
            letGo();
            if (after != 0 || !vp_nextFrame(out)) {
                memset(out, 0, VP_FRAME_SAMPLES * sizeof(*out));
                after++;
            }
            outputStream_sync(stream, true);
        }
        audioStream_stop(stream);
    }
    promptAsked = false;
}
#endif

#ifdef CONFIG_STATIC_STACKS
/* A stack set aside: the thread stays, and rests while speech is stopped */
static uint64_t speechStack[THREAD_STACK / 8];
static volatile bool resting = true;

static void *playback(void *arg)
{
    (void)arg;
    for (;;) {
#ifdef CONFIG_VP_SPEEX
        if (promptBusy) {   /* Also when it was called off since */
            resting = true; /* Of what is received */
            playPrompt();
            promptBusy = false;
            continue;
        }
#endif
        if (stopRequest) {
            resting = true;
            sleepFor(0, 20);
        } else if (queued() >= PREBUFFER_FRAMES || alertFrames != 0) {
            resting = false;
            playBurst();
        } else {
            resting = false;
            sleepFor(0, 10);
        }
    }
    return NULL;
}
#else
static void *playback(void *arg)
{
    (void)arg;
    while (!stopRequest) {
        if (queued() >= PREBUFFER_FRAMES || alertFrames != 0)
            playBurst();
        else
            sleepFor(0, 10);
    }
    return NULL;
}
#endif

#ifdef CONFIG_STATIC_STACKS
/** The thread, once and for all. @return false if there is none */
static bool createThread(void)
{
    static bool created;
    if (!created) {
        pthread_attr_init(&attr);
        pthread_attr_setstack(&attr, speechStack, sizeof(speechStack));
        /* Before the rtx thread: it decodes for longer than the speaker can
         * wait, and a frame of speech takes little */
        struct sched_param first = { .sched_priority = 0 };
        pthread_attr_setschedparam(&attr, &first);
        created = pthread_create(&thread, &attr, playback, NULL) == 0;
    }
    return created;
}
#endif

#ifdef CONFIG_VP_SPEEX
void tetraSpeech_prompt(pathId path)
{
    if (!createThread())
        return;
    promptPath = path;
    promptAsked = true;
    promptBusy = true;
}

bool tetraSpeech_prompting(void)
{
    return promptBusy;
}

void tetraSpeech_promptStop(void)
{
    promptAsked = false;
    while (promptBusy)
        sleepFor(0, 5);
}
#endif

void tetraSpeech_start(void)
{
    if (running)
        return;

    pthread_mutex_lock(&queueMutex);
    queueHead = queueCount = 0;
    pthread_mutex_unlock(&queueMutex);
    followTn = 0;
    stopRequest = false;
#ifdef CONFIG_REPLAY
    tagged = false;
#endif

#ifdef CONFIG_STATIC_STACKS
    running = createThread();
#else
    pthread_attr_init(&attr);
#ifdef __ZEPHYR__
    heapStack = malloc(THREAD_STACK);
    pthread_attr_setstack(&attr, heapStack != NULL ? heapStack : spareStack,
                          THREAD_STACK);
#else
    pthread_attr_setstacksize(&attr, THREAD_STACK);
#endif
    running = pthread_create(&thread, &attr, playback, NULL) == 0;
#ifdef __ZEPHYR__
#ifdef CONFIG_TETRA_LOG
    /* From the rtx thread, as the rest of the log */
    struct mallinfo mi = mallinfo();
    tetraLog_printf(getTick(), "speech: %s, stack %s, heap %u used %u free",
                    running ? "started" : "NOT STARTED",
                    heapStack != NULL ? "in the heap" : "spare",
                    (unsigned)mi.uordblks, (unsigned)mi.fordblks);
#endif
    if (!running) {
        free(heapStack);
        heapStack = NULL;
    }
#endif
#endif
}

void tetraSpeech_stop(void)
{
    if (!running)
        return;

    stopRequest = true;
#ifdef CONFIG_STATIC_STACKS
    while (!resting)
        sleepFor(0, 5);
#else
    pthread_join(thread, NULL);
#endif
    running = false;
#ifdef __ZEPHYR__
    free(heapStack);
    heapStack = NULL;
#endif
}

void tetraSpeech_traffic(const struct tetra_traffic *t)
{
    if (!running || t->encrypted || t->circuit_type != 0)
        return;

    /*
     * One decoder plays one stream: follow the timeslot of the first speech
     * heard and ignore the others, or two calls on different timeslots would
     * be interleaved frame by frame. Move on once the followed timeslot has
     * been quiet for as long as the speaker is held after speech.
     */
    long long now = getTick();
    if (followTn != 0 && t->time.tn != followTn
        && now - followLast < FOLLOW_HOLD_MS) {
        statOtherTs++;
        return;
    }
    followTn = t->time.tn;
    followLast = now;

    struct tetra_speech sp;
    tetra_speech_decode(&channelWs, t, &sp);

    pthread_mutex_lock(&queueMutex);
    for (int i = 0; i < 2; i++) {
        /* On overflow drop the oldest frame */
        if (queueCount == QUEUE_FRAMES) {
            queueHead = (queueHead + 1) % QUEUE_FRAMES;
            queueCount--;
        }
        struct frame *f = &queue[(queueHead + queueCount) % QUEUE_FRAMES];
        memcpy(f->bits, sp.bits[i], OA_FRAME_BITS);
        f->bfi = sp.bfi[i];
        queueCount++;
        statFrames++;
        if (sp.bfi[i])
            statBad++;
    }
    pthread_mutex_unlock(&queueMutex);

#ifdef CONFIG_TETRA_CALLREC
    /* Saved calls keep the frames as received */
    for (int i = 0; i < 2; i++)
        tetraCallRec_frame(sp.bits[i], sp.bfi[i]);
#endif
}

void tetraSpeech_follow(uint8_t tn)
{
    if (!running || tn < 1 || tn > 4 || tn == followTn)
        return;

    followTn = tn;
    followLast = getTick();
    pthread_mutex_lock(&queueMutex);
    queueHead = queueCount = 0;
    pthread_mutex_unlock(&queueMutex);
}

void tetraSpeech_drop(void)
{
    if (!running)
        return;
    pthread_mutex_lock(&queueMutex);
    queueHead = queueCount = 0;
    pthread_mutex_unlock(&queueMutex);
}

void tetraSpeech_alert(void)
{
    alertFrames = ALERT_FRAMES;
}

bool tetraSpeech_playing(void)
{
    return playing;
}

void tetraSpeech_playStats(uint32_t *played, uint32_t *busy, uint32_t *noStream,
                           uint32_t *noBuffer, uint32_t *bursts,
                           uint32_t *streams)
{
    *bursts = playBursts;
    *streams = playStreams;
    *played = playFrames;
    *busy = playBusy;
    *noStream = playNoStream;
    *noBuffer = playNoBuffer;
}

void tetraSpeech_stats(uint32_t *frames, uint32_t *bad, uint32_t *otherTs)
{
    *frames = statFrames;
    *bad = statBad;
    *otherTs = statOtherTs;
}

#else  /* CONFIG_TETRA_SPEECH */

bool tetraSpeech_playing(void)
{
    return false;
}

void tetraSpeech_stats(uint32_t *frames, uint32_t *bad, uint32_t *otherTs)
{
    *frames = *bad = *otherTs = 0;
}

void tetraSpeech_playStats(uint32_t *played, uint32_t *busy, uint32_t *noStream,
                           uint32_t *noBuffer, uint32_t *bursts,
                           uint32_t *streams)
{
    *played = *busy = *noStream = *noBuffer = *bursts = *streams = 0;
}

void tetraSpeech_start(void)
{
}

void tetraSpeech_stop(void)
{
}

void tetraSpeech_traffic(const struct tetra_traffic *t)
{
    (void)t;
}

void tetraSpeech_follow(uint8_t tn)
{
    (void)tn;
}

void tetraSpeech_drop(void)
{
}

void tetraSpeech_alert(void)
{
}

#endif /* CONFIG_TETRA_SPEECH */
