/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include "protocols/M17/Demodulator.hpp"
#include "protocols/M17/DSP.hpp"
#include "protocols/M17/Utils.hpp"
#include "core/audio_stream.h"
#include <math.h>
#include <cstring>
#include <stdio.h>

using namespace M17;

#ifdef ENABLE_DEMOD_LOG

#include "core/ringbuf.hpp"
#include <atomic>
#ifndef PLATFORM_LINUX
#include "drivers/usb_vcom.h"
#endif

typedef struct
{
    int16_t sample;
    int32_t conv;
    float   conv_th;
    int32_t sample_index;
    float   qnt_pos_avg;
    float   qnt_neg_avg;
    int32_t symbol;
    int32_t frame_index;
    uint8_t flags;
    uint8_t _empty;
}
__attribute__((packed)) log_entry_t;

#ifdef PLATFORM_LINUX
#define LOG_QUEUE 160000
#else
#define LOG_QUEUE 1024
#endif

static RingBuffer< log_entry_t, LOG_QUEUE > logBuf;
static std::atomic_bool dumpData;
static bool      logRunning;
static bool      trigEnable;
static bool      triggered;
static uint32_t  trigCnt;
static pthread_t logThread;

static void *logFunc(void *arg)
{
    (void) arg;

    #ifdef PLATFORM_LINUX
    FILE *csv_log = fopen("demod_log.csv", "w");
    fprintf(csv_log, "Sample,Convolution,Threshold,Index,Max,Min,Symbol,I,Flags\n");
    #endif

    uint8_t emptyCtr = 0;

    while(logRunning)
    {
        if(dumpData)
        {
            // Log up to four entries filled with zeroes before terminating
            // the dump.
            log_entry_t entry;
            memset(&entry, 0x00, sizeof(log_entry_t));
            if(logBuf.pop(entry, false) == false) emptyCtr++;

            if(emptyCtr >= 100)
            {
                dumpData = false;
                emptyCtr = 0;
                #ifdef PLATFORM_LINUX
                logRunning = false;
                #endif
            }

            #ifdef PLATFORM_LINUX
            fprintf(csv_log, "%d,%d,%f,%d,%f,%f,%d,%d,%d\n",
                    entry.sample,
                    entry.conv,
                    entry.conv_th,
                    entry.sample_index,
                    entry.qnt_pos_avg,
                    entry.qnt_neg_avg,
                    entry.symbol,
                    entry.frame_index,
                    entry.flags);
            fflush(csv_log);
            #else
            vcom_writeBlock(&entry, sizeof(log_entry_t));
            #endif
        }
    }

    #ifdef PLATFORM_LINUX
    fclose(csv_log);
    exit(-1);
    #endif

    return NULL;
}

static inline void pushLog(const log_entry_t& e)
{
    /*
     * 1) do not push data to log while dump is in progress
     * 2) if triggered, increase the counter
     * 3) fill half of the buffer with entries after the trigger, then start dump
     * 4) if buffer is full, erase the oldest element
     * 5) push data without blocking
     */

    if(dumpData) return;
    if(triggered) trigCnt++;
    if(trigCnt >= LOG_QUEUE/2)
    {
        dumpData  = true;
        triggered = false;
        trigCnt   = 0;
    }
    if(logBuf.full()) logBuf.eraseElement();
    logBuf.push(e, false);
}

#endif


#ifdef CONFIG_DMR_RESTORE
/*
 * Sampled as the other digital modes (OpMode_DMR.cpp), 30 ms at 48 kHz at a
 * time: the lows the board takes off are put back at that rate, then two
 * samples make one.
 */
static constexpr size_t RAW_HALF = 1440;
static constexpr uint32_t RAW_RATE = 48000;
extern int16_t dmrBaseband[2 * RAW_HALF];
#endif

Demodulator::Demodulator() : basebandId(-1), basebandPath(-1),
                             noSamples(false)
{

}

Demodulator::~Demodulator()
{
    terminate();
}

void Demodulator::init()
{
    /*
     * Allocate a chunk of memory to contain two complete buffers for baseband
     * audio. Split this chunk in two separate blocks for double buffering using
     * placement new.
     */

    #ifdef CONFIG_DMR_RESTORE
    // DMR's, one mode runs at a time
    baseband_buffer = dmrBaseband;
    #elif defined(CONFIG_M17_SECTION)
    // One demodulator in the firmware: a fixed buffer, the heap has no room
    static int16_t samples[2 * SAMPLE_BUF_SIZE]
        __attribute__((section(CONFIG_M17_SECTION), aligned(8)));
    memset(samples, 0, sizeof(samples));
    baseband_buffer = samples;
    #else
    delete[] baseband_buffer;
    baseband_buffer = new int16_t[2 * SAMPLE_BUF_SIZE]();
    #endif
    demodFrame      = std::make_unique< frame_t >();
    readyFrame      = std::make_unique< frame_t >();

    reset();

    #ifdef ENABLE_DEMOD_LOG
    logRunning = true;
    triggered  = false;
    dumpData   = false;
    trigEnable = false;
    trigCnt    = 0;
    pthread_create(&logThread, NULL, logFunc, NULL);
    #endif
}

void Demodulator::terminate()
{
    // Ensure proper termination of baseband sampling
    stopBasebandSampling();

    // Delete the buffers and deallocate memory.
    #if !defined(CONFIG_M17_SECTION) && !defined(CONFIG_DMR_RESTORE)
    delete[] baseband_buffer;
    #endif
    baseband_buffer = nullptr;
    demodFrame.reset();
    readyFrame.reset();

    #ifdef ENABLE_DEMOD_LOG
    logRunning = false;
    #endif
}

void Demodulator::startBasebandSampling()
{
    basebandPath = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_RX);
    #ifdef CONFIG_DMR_RESTORE
    basebandId = audioStream_start(basebandPath, baseband_buffer,
                                   2 * RAW_HALF, RAW_RATE,
                                   STREAM_INPUT | BUF_CIRC_DOUBLE);
    #else
    basebandId = audioStream_start(basebandPath, baseband_buffer,
                                   2 * SAMPLE_BUF_SIZE, RX_SAMPLE_RATE,
                                   STREAM_INPUT | BUF_CIRC_DOUBLE);
    #endif

    reset();
}

void Demodulator::stopBasebandSampling()
{
    audioStream_terminate(basebandId);
    audioPath_release(basebandPath);

    // Stream slots are reused once released: forget both ids
    basebandId   = -1;
    basebandPath = -1;
}

const frame_t& Demodulator::getFrame()
{
    // When a frame is read is not new anymore
    newFrame = false;
    return *readyFrame;
}

bool Demodulator::isLocked()
{
    return (demodState == DemodState::LOCKED)
        || (demodState == DemodState::SYNC_UPDATE);
}

bool Demodulator::sample(int16_t rawSample, bool invertPhase)
{
    // Apply DC removal filter
    int16_t sample = dsp_dcBlockFilter(&dcBlock, rawSample);

    // Apply RRC on the baseband sample
    float           elem   = static_cast< float >(sample);
    if(invertPhase) elem   = 0.0f - elem;
    sample = static_cast< int16_t >(rrc_24k(elem));

    // Clock recovery reset MUST come before sampling
    if((sampleIndex == 0) && resetClockRec) {
        clockRec.reset();
        resetClockRec = false;
        updateSampPoint = false;
    }

    // Update sample point only when "far enough" from the last sampling,
    // to avoid sampling issues when SP rolls over.
    int diff = samplingPoint - sampleIndex;
    if(updateSampPoint && (std::abs(diff) == SAMPLES_PER_SYMBOL/2)) {
        clockRec.update();
        samplingPoint = clockRec.samplingPoint();
        updateSampPoint = false;
    }

    clockRec.sample(sample);
    correlator.sample(sample);
    corrThreshold = sampleFilter(std::abs(sample));

    switch(demodState)
    {
        case DemodState::INIT:
        {
            if(initCount == 0)
                demodState = DemodState::UNLOCKED;
            else
                initCount -= 1;
        }
            break;

        case DemodState::UNLOCKED:
            unlockedState();
            break;

        case DemodState::SYNCED:
            syncedState();
            break;

        case DemodState::LOCKED:
            lockedState(sample);
            break;

        case DemodState::SYNC_UPDATE:
            syncUpdateState();
            break;
    }

    sampleCount += 1;
    sampleIndex  = (sampleIndex + 1) % SAMPLES_PER_SYMBOL;

    return newFrame;
}

bool Demodulator::update(const bool invertPhase)
{
    // Audio path closed, nothing to do
    noSamples = true;
    if(audioPath_getStatus(basebandPath) != PATH_OPEN)
        return false;

    // Read samples from the ADC
    dataBlock_t baseband = inputStream_getData(basebandId);
    if(baseband.data == NULL)
        return false;
    noSamples = false;

    #ifdef CONFIG_DMR_RESTORE
    if(!lowsRestore_block(&lows, baseband.data, baseband.len))
        return false;
    baseband.len /= 2;
    for(size_t i = 0; i < baseband.len; i++)
        baseband.data[i] = (baseband.data[2 * i] + baseband.data[2 * i + 1]) / 2;
    #endif

    // Process samples
    for(size_t i = 0; i < baseband.len; i++)
        sample(baseband.data[i], invertPhase);

    return newFrame;
}

void Demodulator::quantize(stream_sample_t sample)
{
    auto outerDeviation = devEstimator.outerDeviation();
    int8_t symbol;

    if(sample > (2 * outerDeviation.first)/3)
    {
        symbol = +3;
    }
    else if(sample < (2 * outerDeviation.second)/3)
    {
        symbol = -3;
    }
    else if(sample > 0)
    {
        symbol = +1;
    }
    else
    {
        symbol = -1;
    }

    setSymbol(*demodFrame, frameIndex, symbol);
    frameIndex += 1;
}

void Demodulator::reset()
{
    sampleIndex     = 0;
    frameIndex      = 0;
    sampleCount     = 0;
    samplingPoint   = 0;
    syncSign        = 0;
    missedSyncs     = 0;
    lastSyncValid   = false;
    corrThreshold   = 0.0f;
    newFrame        = false;
    resetClockRec   = false;
    updateSampPoint = false;
    demodState      = DemodState::INIT;
    initCount       = RX_SAMPLE_RATE / 50;  // 50ms of init time

    dsp_resetState(dcBlock);
    #ifdef CONFIG_DMR_RESTORE
    lows = {};
    #endif
    rrc_24k.reset();
    correlator.reset();
    lsfSync.reset();
    sampleFilter.reset();
    devEstimator.init({0, 0});
    clockRec.reset();
}

void Demodulator::unlockedState()
{
    int32_t syncThresh = static_cast< int32_t >(corrThreshold * 33.0f);

    // The stream syncword is the LSF one inverted: the LSF synchronizer
    // detects both, as a positive or a negative correlation peak.
    // Not on the packet syncword: packets need the LSF, and voice mimics it
    syncSign = lsfSync.update(correlator, syncThresh, -syncThresh);
    if(syncSign != 0) {
        samplingPoint = lsfSync.samplingIndex();
        missedSyncs   = 0;
        demodState = DemodState::SYNCED;
    }
}

void Demodulator::quantizeSyncword(const uint32_t samplePoint)
{
    frameIndex = 0;
    auto deviation = correlator.maxDeviation(samplePoint);

    // Initialise deviation estimator before quantizing so that the
    // quantizer thresholds are based on the actual signal level.
    devEstimator.init(deviation);

    // Quantize the syncword taking data from the correlator memory.
    for(size_t i = 0; i < SYNCWORD_SAMPLES; i++) {
        size_t  pos = (correlator.index() + i) % SYNCWORD_SAMPLES;

        if((pos % SAMPLES_PER_SYMBOL) == samplePoint) {
            int16_t val = correlator.data()[pos];
            quantize(val);
        }
    }
}

bool Demodulator::validSyncSigns(const frame_t &frame)
{
    static constexpr uint8_t SIGNS = 0xAA;
    const uint8_t signs[2] = { static_cast< uint8_t >(frame[0] & SIGNS),
                               static_cast< uint8_t >(frame[1] & SIGNS) };

    for(const syncw_t &sync :
        { LSF_SYNC_WORD, STREAM_SYNC_WORD, PACKET_SYNC_WORD })
    {
        syncw_t target = { static_cast< uint8_t >(sync[0] & SIGNS),
                           static_cast< uint8_t >(sync[1] & SIGNS) };
        if(compareSyncwords(signs, target, 1))
            return true;
    }

    return false;
}

void Demodulator::syncedState()
{
    quantizeSyncword(samplingPoint);

    // Positive correlation peak: LSF syncword, negative: stream syncword
    const syncw_t &syncword = (syncSign > 0) ? LSF_SYNC_WORD : STREAM_SYNC_WORD;
    bool valid = compareSyncwords(demodFrame->data(), syncword, 0);

    if(valid) {
        // Forget the symbol timing gathered before this lock
        demodState    = DemodState::LOCKED;
        resetClockRec = true;
    } else {
        demodState = DemodState::UNLOCKED;
    }

    lastSyncValid = valid;
}

void Demodulator::lockedState(int16_t sample)
{
    if(sampleIndex != samplingPoint)
        return;

    quantize(sample);
    devEstimator.sample(sample);

    // Update only between two valid syncwords, so dropout noise is left out
    if(frameIndex == SYNCWORD_SYMBOLS) {
        bool valid = validSyncSigns(*demodFrame);

        if(valid && lastSyncValid)
            devEstimator.update();
        else
            devEstimator.reinit();

        lastSyncValid = valid;
    }

    if(frameIndex == FRAME_SYMBOLS) {
        std::swap(readyFrame, demodFrame);

        frameIndex = 0;
        newFrame = true;
        updateSampPoint = true;
        demodState = DemodState::SYNC_UPDATE;
    }
}

void Demodulator::syncUpdateState()
{
    // Check the frame just completed, swapped into readyFrame
    bool valid = compareSyncwords(readyFrame->data(), LSF_SYNC_WORD, 1)
               | compareSyncwords(readyFrame->data(), STREAM_SYNC_WORD, 1)
               | compareSyncwords(readyFrame->data(), PACKET_SYNC_WORD, 1);

    bool eot = compareSyncwords(readyFrame->data(), EOT_SYNC_WORD, 1);

    // Noise forms one syncword now and then, rarely two in a row: a new lock
    // is lost on its first missed sync, a verified one on the fifth in a row.
    // The first check is of the acquisition syncword: zero becomes one.
    if(valid)
        missedSyncs = (missedSyncs > 0) ? 5 : 1;
    else
        missedSyncs -= 1;

    // The lock is lost when the count reaches zero or on an EOT frame.
    if((missedSyncs == 0) || eot)
        demodState = DemodState::UNLOCKED;
    else
        demodState = DemodState::LOCKED;
}

constexpr std::array < float, 3 > Demodulator::sfNum;
constexpr std::array < float, 3 > Demodulator::sfDen;
