/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <new>
#include <cstddef>
#include <cstring>
#include "hwconfig.h"
#include "protocols/M17/Modulator.hpp"
#include "protocols/M17/Utils.hpp"
#include "protocols/M17/DSP.hpp"

#if defined(PLATFORM_LINUX)
#include <stdio.h>
#endif

using namespace M17;


Modulator::Modulator()
{

}

Modulator::~Modulator()
{
    terminate();
}

void Modulator::init()
{
    /*
     * Allocate a chunk of memory to contain two complete buffers for baseband
     * audio.
     */

    #ifdef CONFIG_M17_SECTION
    // One modulator in the firmware: a fixed buffer, the heap has no room
    static int16_t samples[2 * FRAME_SAMPLES]
        __attribute__((section(CONFIG_M17_SECTION), aligned(8)));
    memset(samples, 0, sizeof(samples));
    baseband_buffer = samples;
    #else
    delete[] baseband_buffer;
    baseband_buffer = new int16_t[2 * FRAME_SAMPLES]();
    #endif
    idleBuffer      = baseband_buffer;
    txRunning       = false;
    #if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    pwmComp.reset();
    #endif
}

void Modulator::terminate()
{
    // Terminate an ongoing stream, if present
    if(txRunning)
    {
        audioStream_terminate(outStream);
        txRunning = false;
    }

    // Always ensure that outgoing audio path is closed
    audioPath_release(outPath);

    // Deallocate memory.
    #ifndef CONFIG_M17_SECTION
    delete[] baseband_buffer;
    #endif
    baseband_buffer = nullptr;
}

bool Modulator::start()
{
    if(txRunning)
        return true;

    #ifndef PLATFORM_LINUX
    outPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
    if(outPath < 0)
        return false;

    // The stream plays the buffer's first half while the preamble goes to the
    // second: it still held the last transmission's last frame, sent again
    // ahead of the preamble (seen on an SDR recording, 2026-12-24)
    memset(baseband_buffer, 0x00, 2*FRAME_SAMPLES * sizeof(int16_t));

    outStream = audioStream_start(outPath, baseband_buffer,
                                  2*FRAME_SAMPLES, TX_SAMPLE_RATE,
                                  STREAM_OUTPUT | BUF_CIRC_DOUBLE);

    if(outStream < 0)
        return false;

    idleBuffer = outputStream_getIdleBuffer(outStream);
    #endif

    txRunning = true;

    return true;
}

void Modulator::sendPreamble()
{
    // Fill symbol buffer with preamble, made of alternated +3 and -3 symbols
    for(size_t i = 0; i < symbols.size(); i += 2)
    {
        symbols[i]     = +3;
        symbols[i + 1] = -3;
    }

    // Generate baseband signal and then start transmission
    symbolsToBaseband();
    sendBaseband();

    // Repeat baseband generation and transmission, this makes the preamble to
    // be long 80ms (two frames)
    symbolsToBaseband();
    sendBaseband();
}

void Modulator::sendFrame(const frame_t& frame)
{
    auto it = symbols.begin();
    for(size_t i = 0; i < frame.size(); i++)
    {
        auto sym = byteToSymbols(frame[i]);
        it       = std::copy(sym.begin(), sym.end(), it);
    }

    symbolsToBaseband();
    sendBaseband();
}

void Modulator::stop()
{
    if(txRunning == false)
        return;

    audioStream_stop(outStream);
    txRunning  = false;
    idleBuffer = baseband_buffer;
    audioPath_release(outPath);

    #if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    pwmComp.reset();
    #endif
}

void Modulator::invertPhase(const bool status)
{
    invPhase = status;
}


#if defined(PLATFORM_RT950) && !defined(CONFIG_M17_RX_ONLY)
/*
 * The level audio_rt950.c expects, Rosa's: DMR's sustained +3 (1944 Hz) is
 * 6345, M17's is 2400 Hz. Not measured for M17.
 */
static float rt950Scale()
{
    static float scale = 0.0f;
    if(scale == 0.0f)
    {
        float dc = 0.0f;
        for(size_t i = 0; i < M17::rrc_taps_48k.size(); i += 10)
            dc += M17::rrc_taps_48k[i];
        scale = (6345.0f * 2400.0f / 1944.0f) / (3.0f * 23000.0f * dc);
    }
    return scale;
}
#endif

void Modulator::symbolsToBaseband()
{
    memset(idleBuffer, 0x00, FRAME_SAMPLES * sizeof(stream_sample_t));

    for(size_t i = 0; i < symbols.size(); i++)
    {
        idleBuffer[i * 10] = symbols[i];
    }

    for(size_t i = 0; i < FRAME_SAMPLES; i++)
    {
        float elem    = static_cast< float >(idleBuffer[i]);
        elem          = M17::rrc_48k(elem * RRC_GAIN) - RRC_OFFSET;
        #if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
        elem          = pwmComp(elem);
        #endif
        #if defined(PLATFORM_RT950) && !defined(CONFIG_M17_RX_ONLY)
        elem *= rt950Scale();
        #endif
        if(invPhase) elem = 0.0f - elem;    // Invert signal phase
        idleBuffer[i] = static_cast< int16_t >(elem);
    }
}

#ifndef PLATFORM_LINUX
void Modulator::sendBaseband()
{
    if(txRunning == false) return;
    if(audioPath_getStatus(outPath) != PATH_OPEN) return;

    // Transmission is ongoing, syncronise with stream end before proceeding
    outputStream_sync(outStream, true);
    idleBuffer = outputStream_getIdleBuffer(outStream);
}
#else
void Modulator::sendBaseband()
{
    FILE *outfile = fopen("/tmp/m17_output.raw", "ab");

    for(size_t i = 0; i < FRAME_SAMPLES; i++)
    {
        auto s = idleBuffer[i];
        fwrite(&s, sizeof(s), 1, outfile);
    }

    fclose(outfile);
}
#endif
