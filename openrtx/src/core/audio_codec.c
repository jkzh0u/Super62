/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/audio_stream.h"
#include "core/audio_codec.h"
#include "core/codec2_pool.h"
#include "core/mic_agc.h"
#include <pthread.h>
#include "core/threads.h"
// codec2 system library has a weird include prefix
#if defined(PLATFORM_LINUX)
#include <codec2/codec2.h>
#else
#include "codec2.h"
#endif
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#ifdef PLATFORM_RT950
#include "kernel.h"
#ifndef CONFIG_M17_RX_ONLY
#include "dmr_rosa_mic.h"
#include "interfaces/delays.h"
#endif
#endif
#include "core/dsp.h"
#include "hwconfig.h"
#ifdef CONFIG_ROGER_BEEP
#include <math.h>
#include "core/roger_beep.h"
#endif
#ifdef CONFIG_REPLAY
#include "core/replay.h"
#include "rtx/rtx.h"
#ifdef CONFIG_TETRA_CALLREC
#include "protocols/TETRA/TetraCallRec.h"
#endif
#endif

#ifdef __ZEPHYR__
#include <zephyr/kernel.h>
/*
 * The Codec2 thread's priority: above the UI and the other OpenRTX threads
 * (the lowest priority, no time slicing), as DMR's speech threads
 * (DMR_SPEECH_PRIORITY): a screen redraw held a frame back past its 20 ms
 */
#define CODEC2_PRIORITY (K_LOWEST_APPLICATION_THREAD_PRIO - 1)
#endif

#define BUF_SIZE 4
#define CODEC2_FRAME_SAMPLES 160 /* Samples per codec2 3200-mode frame */
#define DMA_BUF_SAMPLES (CODEC2_FRAME_SAMPLES * 2) /* Double-buffered DMA */

#ifndef CONFIG_MIC_GAIN
#define CONFIG_MIC_GAIN 1
#endif

/*
 * The microphone's automatic gain (core/mic_agc.h) brings M17's speech to
 * this peak, of full scale, as in the other digital modes: below where
 * mic_agc.c starts rounding peaks off. The fixed CONFIG_MIC_GAIN squeezed
 * speech close to the microphone, heard as clipping on a recording
 * (2026-12-24). CONFIG_MIC_GAIN is still the gain while nobody speaks.
 */
#define MIC_TARGET 0.5f

/* Settings > Transmit > Mic gain */
static volatile float micTrim = 1.0f;

#ifndef CONFIG_MIC_OVERSAMPLE
#define CONFIG_MIC_OVERSAMPLE 1
#endif

static pathId audioPath;

static uint8_t initCnt = 0;
static bool running;

static bool reqStop;
static pthread_t codecThread;
static pthread_attr_t codecAttr;
static pthread_mutex_t data_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t init_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wakeup_cond = PTHREAD_COND_INITIALIZER;

static uint8_t readPos;
static uint8_t writePos;
static uint8_t numElements;
static uint64_t dataBuffer[BUF_SIZE];

static void *encodeFunc(void *arg);
static void *decodeFunc(void *arg);
static bool startThread(const pathId path, void *(*func)(void *));
static void stopThread();

void codec_init()
{
    pthread_mutex_lock(&init_mutex);
    initCnt += 1;
    pthread_mutex_unlock(&init_mutex);

    if (initCnt > 0)
        return;

    running = false;
    readPos = 0;
    writePos = 0;
    numElements = 0;
}

void codec_terminate()
{
    pthread_mutex_lock(&init_mutex);
    initCnt -= 1;
    pthread_mutex_unlock(&init_mutex);

    if (initCnt > 0)
        return;

    if (running)
        stopThread();
}

void codec_setMicGain(int8_t steps)
{
    micTrim = micAgc_trim(steps);
}

bool codec_startEncode(const pathId path)
{
    return startThread(path, encodeFunc);
}

bool codec_startDecode(const pathId path)
{
    return startThread(path, decodeFunc);
}

void codec_stop(const pathId path)
{
    if (running == false)
        return;

    if (audioPath != path)
        return;

    stopThread();
}

bool codec_running()
{
    return running;
}

int codec_popFrame(uint8_t *frame, const bool blocking)
{
    if (running == false)
        return -EPERM;

    uint64_t element;

    // No data available and non-blocking call: just return false.
    if ((numElements == 0) && (blocking == false))
        return -EAGAIN;

    // Blocking call: wait until some data is pushed
    pthread_mutex_lock(&data_mutex);
    while ((numElements == 0) && running) {
        pthread_cond_wait(&wakeup_cond, &data_mutex);
    }
    if (numElements == 0) {
        // The encoder stopped while this waited
        pthread_mutex_unlock(&data_mutex);
        return -EPERM;
    }

    element = dataBuffer[readPos];
    readPos = (readPos + 1) % BUF_SIZE;
    numElements -= 1;
    pthread_mutex_unlock(&data_mutex);

    // Do memcpy after mutex unlock to reduce execution time spent inside the
    // critical section
    memcpy(frame, &element, 8);

    return 0;
}

int codec_pushFrame(const uint8_t *frame, const bool blocking)
{
    if (running == false)
        return -EPERM;

    // Copy data to a temporary variable before mutex lock to reduce execution
    // time spent inside the critical section
    uint64_t element;
    memcpy(&element, frame, 8);

    // No space available and non-blocking call: return
    if ((numElements >= BUF_SIZE) && (blocking == false))
        return -EAGAIN;

    // Blocking call: wait until there is some free space
    pthread_mutex_lock(&data_mutex);
    while (numElements >= BUF_SIZE) {
        pthread_cond_wait(&wakeup_cond, &data_mutex);
    }

    // There is free space, push data into the queue
    dataBuffer[writePos] = element;
    writePos = (writePos + 1) % BUF_SIZE;
    numElements += 1;

    pthread_mutex_unlock(&data_mutex);
    return 0;
}

#ifdef CONFIG_ROGER_BEEP
/* Tones encoded in place of the microphone, a 20 ms frame each
 * (codec_sendTones()) */
static uint16_t tones[ROGER_BEEP_MAX_FRAMES];
static volatile size_t tonesN;
static volatile size_t tonesAt;

void codec_sendTones(const uint16_t *hz, size_t n)
{
    if (n > ROGER_BEEP_MAX_FRAMES)
        n = ROGER_BEEP_MAX_FRAMES;
    pthread_mutex_lock(&data_mutex);
    memcpy(tones, hz, n * sizeof(hz[0]));
    tonesAt = 0;
    tonesN = n;
    pthread_mutex_unlock(&data_mutex);
}

bool codec_tonesDone(void)
{
    /* No encoder, nothing will take them */
    return !running || (tonesAt >= tonesN);
}

/** The next tone frame over the microphone's samples, if one is due */
static void toneFrame(int16_t *pcm, size_t n)
{
    static float phase;
    pthread_mutex_lock(&data_mutex);
    bool due = tonesAt < tonesN;
    uint16_t hz = due ? tones[tonesAt++] : 0;
    pthread_mutex_unlock(&data_mutex);
    if (!due)
        return;
    /* About a third of full scale, as loud as speech after the gain */
    for (size_t i = 0; i < n; i++) {
        pcm[i] = (hz == 0) ? 0 : (int16_t)(10000.0f * sinf(phase));
        phase += 2.0f * 3.14159265f * (float)hz / 8000.0f;
        if (phase > 2.0f * 3.14159265f)
            phase -= 2.0f * 3.14159265f;
    }
}
#endif

/* A saved call playing is stopped by PTT and by a received call, and closes
 * its Codec2 within a few frames: wait for it this long, ms */
#define CODEC2_WAIT_MS 200

/* What the last encoder or decoder did, for the log (codec_getReport()) */
static struct codecReport report;
static volatile bool reportReady;

/** A clock for the time a frame takes, us; 0 where there is none */
static uint32_t clockUs(void)
{
#ifdef __ZEPHYR__
    return k_cyc_to_us_floor32(k_cycle_get_32());
#else
    return 0;
#endif
}

static struct CODEC2 *createCodec(bool encoding)
{
    reportReady = false;
    memset(&report, 0, sizeof(report));
    report.encoding = encoding;
    struct CODEC2 *codec2 = codec2Pool_open(CODEC2_WAIT_MS);
    report.started = (codec2 != NULL);
    if (codec2 == NULL)
        reportReady = true;
    return codec2;
}

static void destroyCodec(struct CODEC2 *codec2)
{
    codec2Pool_close(codec2);
    reportReady = true;
}

/** Count a frame that took from startUs until now */
static void countFrame(uint32_t startUs)
{
    uint32_t us = clockUs() - startUs;
    report.frames++;
    report.totalUs += us;
    if (us > report.worstUs)
        report.worstUs = us;
}

bool codec_getReport(struct codecReport *out)
{
    if (!reportReady)
        return false;
    *out = report;
    reportReady = false;
    return true;
}

/** The encoder or decoder stopped: wake a codec_popFrame() waiting */
static void codecStopped(void)
{
    pthread_mutex_lock(&data_mutex);
    running = false;
    pthread_cond_broadcast(&wakeup_cond);
    pthread_mutex_unlock(&data_mutex);
}

/** Bring a frame of microphone samples to its level, for the encoder */
static void micLevel(struct micAgc *agc, int16_t *pcm, size_t n)
{
#ifdef CONFIG_NO_TX
    // Nothing is spoken into this one
    (void)agc;
    (void)pcm;
    (void)n;
#else
    // The encoding thread only, and not on its stack: codec2 uses most of it
#ifdef CONFIG_CODEC2_STACK_SECTION
    static float x[CODEC2_FRAME_SAMPLES]
        __attribute__((section(CONFIG_CODEC2_STACK_SECTION), aligned(4)));
#else
    static float x[CODEC2_FRAME_SAMPLES];
#endif
    if (n > CODEC2_FRAME_SAMPLES)
        n = CODEC2_FRAME_SAMPLES;
    for (size_t i = 0; i < n; i++)
        x[i] = (float)pcm[i] / 32768.0f;
    micAgc_process(agc, micTrim, x, n);
    for (size_t i = 0; i < n; i++)
        pcm[i] = (int16_t)(x[i] * 32767.0f);
#endif
}

/** An encoded frame onto the queue */
static void queueFrame(uint64_t frame)
{
    pthread_mutex_lock(&data_mutex);

    // If buffer is full erase the oldest frame
    if (numElements >= BUF_SIZE) {
        readPos = (readPos + 1) % BUF_SIZE;
    }

    dataBuffer[writePos] = frame;
    writePos = (writePos + 1) % BUF_SIZE;

    if (numElements == 0)
        pthread_cond_signal(&wakeup_cond);

    if (numElements < BUF_SIZE)
        numElements += 1;

    pthread_mutex_unlock(&data_mutex);
}

#if defined(PLATFORM_RT950) && !defined(CONFIG_M17_RX_ONLY)
/*
 * The RT-950 Pro, as Rosa: frames of speech the audio driver reads with the
 * modulator's stream, already filtered, gated and levelled, their peaks below
 * 3800 (targets/rt950/dmr_rosa_mic.c).
 */
static void *encodeFunc(void *arg)
{
    pathId iPath = *((pathId *)arg);
    struct CODEC2 *codec2 = createCodec(true);

    while (codec2 != NULL && reqStop == false) {
        if (audioPath_getStatus(iPath) != PATH_OPEN)
            break;

        static int16_t pcm[ROSA_MIC_FRAME]
            __attribute__((section(CONFIG_CODEC2_STACK_SECTION)));
        if (!rt950_rosaMicRead(pcm)) {
            sleepFor(0, 2);
            continue;
        }
        for (unsigned i = 0; i < ROSA_MIC_FRAME; i++) {
            int32_t v = 4 * (int32_t)pcm[i];
            pcm[i] = (v > 32767) ? 32767 : (v < -32768) ? -32768 : (int16_t)v;
        }
        uint64_t frame = 0;
#ifdef CONFIG_ROGER_BEEP
        toneFrame(pcm, ROSA_MIC_FRAME);
#endif
        codec2_encode(codec2, (uint8_t *)&frame, pcm);
        queueFrame(frame);
    }

    if (codec2 != NULL)
        destroyCodec(codec2);
    if (reqStop == false)
        pthread_detach(pthread_self());
    codecStopped();
    return NULL;
}
#else
static void *encodeFunc(void *arg)
{
    streamId iStream;
    pathId iPath = *((pathId *)arg);
    struct CODEC2 *codec2;
    struct dcBlock dcBlock;
    struct micAgc agc;
#if CONFIG_MIC_OVERSAMPLE > 1
#ifdef CONFIG_CODEC2_STACK_SECTION
    // Not on the stack (16 kB, codec2 uses most of it): 1.5 kB of filter
    static struct firDecimatorState decimator
        __attribute__((section(CONFIG_CODEC2_STACK_SECTION), aligned(4)));
#else
    struct firDecimatorState decimator;
#endif
#endif

#ifdef __ZEPHYR__
    // Above the UI, below the rtx thread in M17 mode (OpMode_M17.cpp)
    k_thread_priority_set(k_current_get(), CODEC2_PRIORITY);
#endif
#ifdef CONFIG_CODEC2_STACK_SECTION
    // In that section, as the stack: the heap is kept for codec2_create()
    static stream_sample_t micBuf[DMA_BUF_SAMPLES * CONFIG_MIC_OVERSAMPLE]
        __attribute__((section(CONFIG_CODEC2_STACK_SECTION), aligned(4)));
    stream_sample_t *adcBuf = micBuf;
#else
    // Allocate on the heap, as the stack isn't big enough for oversampling
    // above 2 or so.
    stream_sample_t *adcBuf = malloc(DMA_BUF_SAMPLES * CONFIG_MIC_OVERSAMPLE
                                     * sizeof(stream_sample_t));
    if (adcBuf == NULL)
        goto exit;
#endif

    iStream = audioStream_start(iPath, adcBuf,
                                DMA_BUF_SAMPLES * CONFIG_MIC_OVERSAMPLE,
                                8000 * CONFIG_MIC_OVERSAMPLE,
                                STREAM_INPUT | BUF_CIRC_DOUBLE);
    if (iStream < 0)
        goto exit;

    dsp_resetState(dcBlock);
    micAgc_init(&agc, MIC_TARGET, (float)CONFIG_MIC_GAIN);
#if CONFIG_MIC_OVERSAMPLE > 1
    dsp_firDecimatorInit(&decimator, CONFIG_MIC_OVERSAMPLE);
#endif
    codec2 = createCodec(true);
    if (codec2 == NULL) {
        audioStream_terminate(iStream);
        goto exit;
    }

    while (reqStop == false) {
        // Invalid audio path, quit
        if (audioPath_getStatus(iPath) != PATH_OPEN)
            break;

        dataBlock_t audio = inputStream_getData(iStream);
        if (audio.data == NULL || audio.len == 0)
            break;

        // Each inputStream_getData call returns exactly
        // CODEC2_FRAME_SAMPLES * CONFIG_MIC_OVERSAMPLE raw samples
        // (one half of the double-buffered DMA transfer).  Decimate
        // through a low-pass FIR: nothing above 4 kHz may fold into the
        // speech.
        size_t outIdx = 0;
        for (size_t i = 0; i < audio.len; i++) {
            int16_t sample = audio.data[i];

#if CONFIG_MIC_OVERSAMPLE > 1
            if (!dsp_firDecimator(&decimator, &sample))
                continue;
#endif

            audio.data[outIdx++] = dsp_dcBlockFilter(&dcBlock, sample);
        }
        // Once a fixed gain: quiet speech stayed quiet, and a louder setting
        // only pushed close speech further into clipping
        micLevel(&agc, (int16_t *)audio.data, outIdx);

        // CODEC2 encodes 160 speech samples (20 ms), into 8 bytes: here we
        // write the new encoded data into a buffer of 16 bytes, writing the
        // first half and then the second one, sequentially.
        // Data ready flag is rised once all the 16 bytes contain new data.
        uint64_t frame = 0;
#ifdef CONFIG_ROGER_BEEP
        toneFrame((int16_t *)audio.data, outIdx);
#endif
        uint32_t startUs = clockUs();
        codec2_encode(codec2, ((uint8_t *)&frame), audio.data);
        countFrame(startUs);

        queueFrame(frame);
    }

    audioStream_terminate(iStream);
    destroyCodec(codec2);

exit:
#ifndef CONFIG_CODEC2_STACK_SECTION
    free(adcBuf);
#endif

    // In case thread terminates due to invalid path or stream error, detach it
    // to ensure that its memory gets freed by the OS.
    if (reqStop == false)
        pthread_detach(pthread_self());

    codecStopped();
    return NULL;
}
#endif

static void *decodeFunc(void *arg)
{
    streamId oStream;
    pathId oPath = *((pathId *)arg);
    int16_t audioBuf[DMA_BUF_SAMPLES];
    struct CODEC2 *codec2;

#ifdef __ZEPHYR__
    // Above the UI, below the rtx thread in M17 mode (OpMode_M17.cpp)
    k_thread_priority_set(k_current_get(), CODEC2_PRIORITY);
#endif
    // Open output stream
    memset(audioBuf, 0x00, DMA_BUF_SAMPLES * sizeof(stream_sample_t));
    oStream = audioStream_start(oPath, audioBuf, DMA_BUF_SAMPLES, 8000,
                                STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (oStream < 0) {
        pthread_detach(pthread_self());
        running = false;
        return NULL;
    }

    codec2 = createCodec(false);
    if (codec2 == NULL) {
        audioStream_stop(oStream);
        pthread_detach(pthread_self());
        running = false;
        return NULL;
    }

    // Ensure that thread start is correctly synchronized with the output
    // stream to avoid having the decode function writing in a memory area
    // being read at the same time by the output stream system causing cracking
    // noises at speaker output. Behaviour observed on both Module17 and MD-UV380
    outputStream_sync(oStream, false);

    while (reqStop == false) {
        // Invalid path, quit
        if (audioPath_getStatus(oPath) != PATH_OPEN)
            break;

        // Try popping data from the queue
        uint64_t frame = 0;
        bool newData = false;

        pthread_mutex_lock(&data_mutex);

        if (numElements != 0) {
            frame = dataBuffer[readPos];
            readPos = (readPos + 1) % BUF_SIZE;
            if (numElements >= BUF_SIZE)
                pthread_cond_signal(&wakeup_cond);

            numElements -= 1;
            newData = true;
        }

        pthread_mutex_unlock(&data_mutex);

        stream_sample_t *audioBuf = outputStream_getIdleBuffer(oStream);
        if (audioBuf == NULL)
            break;

        if (newData) {
            uint32_t startUs = clockUs();
            codec2_decode(codec2, audioBuf, ((uint8_t *)&frame));
            countFrame(startUs);
#ifdef CONFIG_REPLAY
            // M17 speech kept for the instant replay and the call history
            replay_record(OPMODE_M17, audioBuf, CODEC2_FRAME_SAMPLES);
#endif
#ifdef CONFIG_TETRA_CALLREC
            // And saved as received, with the calls of the other modes
            callRec_codec2((const uint8_t *)&frame);
#endif

#ifdef PLATFORM_MD3x0
            // Bump up volume a little bit, as on MD3x0 is quite low
            for (size_t i = 0; i < CODEC2_FRAME_SAMPLES; i++)
                audioBuf[i] *= 2;
#endif

        } else {
            memset(audioBuf, 0x00, CODEC2_FRAME_SAMPLES * sizeof(int16_t));
        }

        outputStream_sync(oStream, true);
    }

    // Stop stream and wait until its effective termination
    audioStream_stop(oStream);
    destroyCodec(codec2);

    // In case thread terminates due to invalid path or stream error, detach it
    // to ensure that its memory gets freed by the OS.
    if (reqStop == false)
        pthread_detach(pthread_self());

    running = false;
    return NULL;
}

static bool startThread(const pathId path, void *(*func)(void *))
{
    // Bad incoming path
    if (audioPath_getStatus(path) != PATH_OPEN)
        return false;

    // Handle access contention when starting the codec thread to ensure that
    // only one call at a time can effectively start the thread.
    pthread_mutex_lock(&init_mutex);
    if (running) {
        // Same path as before, path open, codec already running: all good.
        if (path == audioPath) {
            pthread_mutex_unlock(&init_mutex);
            return true;
        }

        // New path takes over the current one only if it has an higher priority
        // or the current one is closed/suspended.
        pathInfo_t newPath = audioPath_getInfo(path);
        pathInfo_t curPath = audioPath_getInfo(audioPath);
        if ((curPath.status == PATH_OPEN) && (curPath.prio >= newPath.prio)) {
            pthread_mutex_unlock(&init_mutex);
            return false;
        } else {
            stopThread();
        }
    }

    running = true;
    audioPath = path;
    pthread_mutex_unlock(&init_mutex);

    readPos = 0;
    writePos = 0;
    numElements = 0;
    reqStop = false;

    pthread_attr_init(&codecAttr);

#if defined(_MIOSIX)
    // Set stack size of CODEC2 thread to 16kB.
    pthread_attr_setstacksize(&codecAttr, CODEC2_THREAD_STKSIZE);

    // Set priority of CODEC2 thread to the maximum one, the same of RTX thread.
    struct sched_param param;
    param.sched_priority = THREAD_PRIO_HIGH;
    pthread_attr_setschedparam(&codecAttr, &param);
#elif defined(__ZEPHYR__) && defined(CONFIG_CODEC2_STACK_SECTION)
    // A fixed stack in that section (on the C62, PSRAM): taken from the heap
    // it left too little there for codec2_create()
    static uint8_t codec_thread_stack[CODEC2_THREAD_STKSIZE]
        __attribute__((section(CONFIG_CODEC2_STACK_SECTION), aligned(8)));
    pthread_attr_setstack(&codecAttr, codec_thread_stack,
                          CODEC2_THREAD_STKSIZE);
#elif defined(PLATFORM_RT950)
    // A fixed stack in the extra memory, ahead of the screen as DMR's speech
    static uint8_t codec_thread_stack[CODEC2_THREAD_STKSIZE]
        __attribute__((section(CONFIG_CODEC2_STACK_SECTION), aligned(8)));
    pthread_attr_setstack(&codecAttr, codec_thread_stack,
                          CODEC2_THREAD_STKSIZE);
    struct sched_param param = { .sched_priority = KERNEL_PRIO_DECODER };
    pthread_attr_setschedparam(&codecAttr, &param);
#elif defined(__ZEPHYR__)
    // Allocate and set the stack for CODEC2 thread
    void *codec_thread_stack = malloc(CODEC2_THREAD_STKSIZE * sizeof(uint8_t));
    pthread_attr_setstack(&codecAttr, codec_thread_stack,
                          CODEC2_THREAD_STKSIZE);
#endif

    // Start thread
    int ret = pthread_create(&codecThread, &codecAttr, func, &audioPath);
    if (ret != 0)
        running = false;

    return running;
}

static void stopThread()
{
    reqStop = true;
    pthread_join(codecThread, NULL);
    running = false;

#if defined(__ZEPHYR__) && !defined(CONFIG_CODEC2_STACK_SECTION)
    void *addr;
    size_t size;

    pthread_attr_getstack(&codecAttr, &addr, &size);
    free(addr);
#endif
}
