/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "interfaces/platform.h"
#include "interfaces/audio.h"
#include "interfaces/delays.h"
#include "interfaces/nvmem.h"
#include "peripherals/spi.h"
#include "core/audio_path.h"
#include "core/chlist.h"
#include "at32f403a.h"
#include "hwconfig.h"
#include "kernel.h"
#include "rt950_flash.h"

static const hwInfo_t hwInfo = {
    .name = "RT-950",
    .hw_version = 0,
    .uhf_band = 1,
    .vhf_band = 1,
    .uhf_maxFreq = 480,
    .uhf_minFreq = 400,
    .vhf_maxFreq = 174,
    .vhf_minFreq = 136,
};

static const struct gpioPin pwrHold = { &GpioA, 11 };
static const struct gpioPin pwrSwitch = { &GpioE, 0 }; /* Low: on */
static const struct gpioPin ledRed = { &GpioC, 13 };
static const struct gpioPin ledGreen = { &GpioC, 14 };
/* Low: pressed. The two on the radio, and the one of what is plugged in */
static const struct gpioPin pttA = { &GpioE, 3 };
static const struct gpioPin pttB = { &GpioE, 2 };
static const struct gpioPin pttPlug = { &GpioE, 6 };
/* Low: a speaker microphone is plugged in, it grounds this */
static const struct gpioPin micPlugged = { &GpioC, 15 };
static const struct gpioPin knobA = { &GpioB, 4 };
static const struct gpioPin knobB = { &GpioB, 5 };

/*
 * Every other output, at the level that keeps it off: first of all the
 * transmitter. Set before the pin is made an output.
 */
static const struct {
    struct gpioPin pin;
    bool high;
} idleOutputs[] = {
    { { &GpioB, 1 }, false },  /* VHF transmit path */
    { { &GpioE, 7 }, false },  /* UHF transmit path */
    { { &GpioE, 14 }, false }, /* HF transmit path */
    { { &GpioA, 5 }, false },  /* Transmit amplifier's drive */
    { { &GpioB, 0 }, false },  /* VHF receive path */
    { { &GpioE, 12 }, false }, /* UHF receive path */
    { { &GpioE, 13 }, false }, /* HF receive path */
    { { &GpioC, 4 }, false },  /* HF relay */
    { { &GpioB, 8 }, false },  /* Speaker amplifier, both pins */
    { { &GpioE, 4 }, false },
    { { &GpioA, 15 }, true },  /* High in receive */
    { { &GpioC, 9 }, false },  { { &GpioC, 12 }, false },
    { { &GpioE, 1 }, false },  { { &GpioE, 9 }, false },
    { { &GpioA, 3 }, false },  { { &GpioB, 2 }, false },
    /* The antenna away from the SI4732, as Radtel's */
    { { &GpioA, 7 }, true },   { { &GpioC, 5 }, false },
    { { &GpioA, 6 }, false },  /* SI4732 held in reset */
    { { &GpioA, 8 }, true },   /* GPS off */
    { { &GpioB, 9 }, false },  /* Bluetooth off */
    { { &GpioC, 10 }, true },  /* A speaker microphone's supply, as Radtel's */
};

/*
 * The transmit paths and the amplifier's drive off, first thing after a reset
 * and before the one a fault makes: the pins float through a reset, and a
 * receiver chip left sending goes on until it is set up again.
 */
void platform_safeState(void)
{
    CRM_APB2EN |= (1u << 2) | (1u << 3) | (1u << 6); /* Ports A, B, E */
    DAC_CTRL = 0; /* PA5 is its channel 2: no effect before it has a clock */
    static const struct gpioPin tx[] = {
        { &GpioA, 5 },
        { &GpioB, 1 },
        { &GpioE, 7 },
        { &GpioE, 14 },
    };
    for (size_t i = 0; i < sizeof(tx) / sizeof(tx[0]); i++) {
        gpioPin_clear(&tx[i]);
        gpioPin_setMode(&tx[i], OUTPUT);
    }
}

/* What scripts/rt950/mkbtf.py may put after the image, each from a whole KB
 * on: Radtel's sideband patch, then a channel list (core/chlist.h) */
extern const uint8_t _image_end[];
#define KB_UP(at) (((at) + 1023) & ~(uintptr_t)1023)

const void *rt950_appended(size_t *room)
{
    const uintptr_t at = KB_UP((uintptr_t)_image_end);
    *room = at < RT950_APP_END ? RT950_APP_END - at : 0;
    return (const void *)at;
}

static void channelListInit(void)
{
    size_t room;
    const uint8_t *at = rt950_appended(&room);
    uint32_t len;
    if (room < 1024)
        return;
    if (memcmp(at, "SI4732SB", 8) == 0) {
        memcpy(&len, at + 8, sizeof(len));
        if (len > room - 1024)
            return;
        len = KB_UP(len + 16);
        at += len;
        room -= len;
    }
    chlist_open(at, room);
}

void platform_init()
{
    /* Ports A to E, pin remapping, ADC1 and 2, TMR8; TMR2, TMR4, TMR6, SPI2, DAC;
     * DMA1 and 2 */
    CRM_APB2EN |= (0x1fu << 2) | (1u << 0) | (3u << 9) | (1u << 13);
    CRM_APB1EN |= (1u << 0) | (1u << 2) | (1u << 4) | (1u << 14) | (1u << 29);
    CRM_AHBEN |= 3u;
    /* The debug port keeps SWD only: PA15, PB3 and PB4 are used. TMR2
     * channel 2 on PB3 */
    IOMUX_REMAP = (2u << 24) | (1u << 8);

    /* Keep the power on, then everything else quiet */
    gpioPin_set(&pwrHold);
    gpioPin_setMode(&pwrHold, OUTPUT);
    for (size_t i = 0; i < sizeof(idleOutputs) / sizeof(idleOutputs[0]); i++) {
        if (idleOutputs[i].high)
            gpioPin_set(&idleOutputs[i].pin);
        else
            gpioPin_clear(&idleOutputs[i].pin);
        gpioPin_setMode(&idleOutputs[i].pin, OUTPUT);
    }
    gpioPin_setMode(&pwrSwitch, INPUT_PULL_UP);
    gpioPin_clear(&ledRed);
    gpioPin_clear(&ledGreen);
    gpioPin_setMode(&ledRed, OUTPUT);
    gpioPin_setMode(&ledGreen, OUTPUT);
    gpioPin_setMode(&pttA, INPUT_PULL_UP);
    gpioPin_setMode(&pttB, INPUT_PULL_UP);
    gpioPin_setMode(&pttPlug, INPUT_PULL_UP);
    gpioPin_setMode(&micPlugged, INPUT_PULL_UP);
    gpioPin_setMode(&knobA, INPUT_PULL_UP);
    gpioPin_setMode(&knobB, INPUT_PULL_UP);

    /*
     * Battery on PA1, ADC1 channel 1: the preempted group, started by
     * software, so that it can be read in between while the ordinary one
     * samples the received audio (audio_rt950.c)
     */
    gpioDev_setMode(&GpioA, 1, ANALOG);
    ADC1_CTRL2 = (1u << 0) | (7u << 12) | (1u << 15);
    delayUs(10);
    ADC1_CTRL2 |= 1u << 3; /* Reset the calibration, then calibrate */
    while (ADC1_CTRL2 & (1u << 3))
        ;
    ADC1_CTRL2 |= 1u << 2;
    while (ADC1_CTRL2 & (1u << 2))
        ;
    ADC1_SPT2 = 7u << 3; /* Longest sampling */
    ADC1_PSQ = 1u << 15;

    /* The microphone's level on PA0: ADC2 channel 0, started by software, so
     * that it never gets in the way of ADC1's samples */
    gpioDev_setMode(&GpioA, 0, ANALOG);
    ADC2_CTRL2 = (1u << 0) | (7u << 17) | (1u << 20);
    delayUs(10);
    ADC2_CTRL2 |= 1u << 3;
    while (ADC2_CTRL2 & (1u << 3))
        ;
    ADC2_CTRL2 |= 1u << 2;
    while (ADC2_CTRL2 & (1u << 2))
        ;
    ADC2_SPT2 = 7u;
    ADC2_OSQ3 = 0;

    channelListInit();
    rt950Flash_init();
    nvm_init();

    rt950_radioInit();
    audio_init();
}

void platform_terminate()
{
    rt950_amplifier(false, false);
    nvm_terminate();
    /* The supply goes with this, unless a charger keeps it up: then start
     * again once the switch is on */
    gpioPin_clear(&pwrHold);
    do {
        delayMs(500);
    } while (gpioPin_read(&pwrSwitch));
    SCB_AIRCR = 0x05FA0004;
    while (1)
        ;
}

uint16_t platform_getVbat()
{
    ADC1_STS = ~(1u << 2);
    /* The audio streams write this register too */
    uint32_t mask;
    __asm__ volatile("mrs %0, primask\n cpsid i" : "=r"(mask));
    ADC1_CTRL2 |= 1u << 21;
    __asm__ volatile("msr primask, %0" ::"r"(mask));
    while (!(ADC1_STS & (1u << 2)))
        ;
    /* 16 counts are 48.2 mV of battery */
    return (uint16_t)((ADC1_PDT1 & 0xfff) * 482u / 160u);
}

bool platform_pwrButtonStatus()
{
    /* Off for 50 ms, not a bounce (called every 5 ms) */
    static uint8_t offReads;
    if (!gpioPin_read(&pwrSwitch))
        offReads = 0;
    else if (offReads < 10)
        offReads++;
    return offReads < 10;
}

/* PTT for 20 ms without a bounce; and nothing from one that is stuck, or
 * held when the radio is turned on, until it has been let go */
#define PTT_STEADY_MS 20
static volatile bool pttPressed;

/* A computer has been heard on the side's socket: its line may be the plug's
 * PTT too, and goes low when the cable loses its power. That PTT is dead from
 * then on, until the radio is turned off and on. */
static volatile bool plugIsComputer;

void rt950_plugIsComputer(void)
{
    plugIsComputer = true;
}

/* The plug's PTT counts once a speaker microphone has been in for this long
 * with its PTT let go: the programming cable uses the same socket, and could
 * hold the line low, with nobody there */
#define PLUG_FREE_MS 500
static volatile bool plugPressed;

static void plugTick(void)
{
    static uint16_t freeMs;
    static uint8_t outMs;
    const bool low = !gpioPin_read(&pttPlug);
    if (gpioPin_read(&micPlugged)) {
        /* A bounce is not a plug pulled out */
        if (outMs < PTT_STEADY_MS)
            outMs++;
        else
            freeMs = 0;
    } else {
        outMs = 0;
        if (freeMs < PLUG_FREE_MS)
            freeMs = low ? 0 : freeMs + 1;
    }
    plugPressed = low && freeMs >= PLUG_FREE_MS && !plugIsComputer;

    /* A speaker microphone in or out for 40 ms */
    static bool plugged;
    static uint8_t changed;
    if (!gpioPin_read(&micPlugged) == plugged) {
        changed = 0;
    } else if (++changed >= 40) {
        changed = 0;
        plugged = !plugged;
        rt950_speakerMic(plugged);
    }
}

static void pttTick(void)
{
    static uint8_t steady;
    static bool seenFree;
    plugTick();
    const bool now = !gpioPin_read(&pttA) || !gpioPin_read(&pttB)
                  || plugPressed;
    if (now == (pttPressed || !seenFree)) {
        steady = 0;
        return;
    }
    if (++steady < PTT_STEADY_MS)
        return;
    steady = 0;
    if (!now)
        seenFree = true;
    pttPressed = now;
}

bool platform_getPttStatus()
{
    return pttPressed;
}

bool platform_plugPtt(void)
{
    return plugPressed;
}

uint8_t platform_getMicLevel()
{
    return rt950_micLevel();
}

/*
 * VOX. PA0 has the envelope of the microphone, whether it is sending or not.
 * It falls slowly, and is dead while the speaker's amplifier is on. What
 * Radtel's firmware keys at is 21 of 255 at its easiest and 101 at its
 * hardest, 10 a step; it goes on down to 8 less.
 */
#define VOX_AFTER_SPEAKER_MS 1500
#define VOX_AFTER_START_MS 5000
#define VOX_LESS 8

bool platform_micPlugged(void)
{
    return !gpioPin_read(&micPlugged);
}

int8_t platform_voxLoud(uint8_t level, bool keyed)
{
    static long long freeAt = VOX_AFTER_START_MS;
    const long long now = getTick();
    /* Not from what is plugged in: that may be the programming cable. Nor
     * while a computer is connected, whose keys can turn VOX on */
    if (!keyed && (rt950_amplifierOn() || platform_micPlugged()
                   || plugIsComputer || rt950_computerOn()))
        freeAt = now + VOX_AFTER_SPEAKER_MS;
    if (now < freeAt)
        return -1;

    ADC2_CTRL2 |= 1u << 22;
    while (!(ADC2_STS & (1u << 1)))
        ;
    const int heard = (ADC2_ODT & 0xfff) >> 4;
    const int from = 121 - 10 * level;
    return heard >= (keyed ? from - VOX_LESS : from);
}

uint8_t platform_getVolumeLevel()
{
    return 0; /* The knob is in the audio path: it can't be read */
}

int8_t platform_getChSelector()
{
    return 0;
}

void platform_ledOn(led_t led)
{
    if (led == GREEN)
        gpioPin_set(&ledGreen);
    else if (led == RED)
        gpioPin_set(&ledRed);
}

void platform_ledOff(led_t led)
{
    if (led == GREEN)
        gpioPin_clear(&ledGreen);
    else if (led == RED)
        gpioPin_clear(&ledRed);
}

const hwInfo_t *platform_getHwInfo()
{
    return &hwInfo;
}

/* ---- The time: counted from when it was set, lost when switched off ---- */

static datetime_t clockTime; /* UTC. Year 0: not set */
static long long clockAt;    /* The tick it was true at */
static pthread_mutex_t clockMutex = PTHREAD_MUTEX_INITIALIZER;

datetime_t platform_getCurrentTime()
{
    pthread_mutex_lock(&clockMutex);
    const long long now = getTick();
    if (clockTime.year == 0)
        clockAt = now;
    /* Asked for several times a second: at most a few steps */
    for (; now - clockAt >= 1000; clockAt += 1000) {
        if (++clockTime.second < 60)
            continue;
        realignTimeInfo(&clockTime);
    }
    const datetime_t t = clockTime;
    pthread_mutex_unlock(&clockMutex);
    return t;
}

void platform_setTime(datetime_t t)
{
    pthread_mutex_lock(&clockMutex);
    clockTime = t;
    clockAt = getTick();
    pthread_mutex_unlock(&clockMutex);
}

/* ---- The knob ---- */

static volatile int8_t knobSteps;

void platform_tick(void)
{
    rt950_gpsTick();
    rt950_txTick();
    pttTick();

    /* Steps of the two contacts, two to a detent */
    static const int8_t step[16] = { 0, -1, 1, 0,  1, 0, 0,  -1,
                                     -1, 0, 0, 1,  0, 1, -1, 0 };
    static uint8_t last = 0xff;
    uint8_t now = (uint8_t)((gpioPin_read(&knobA) ? 2 : 0)
                            | (gpioPin_read(&knobB) ? 1 : 0));
    if (last != 0xff)
        knobSteps = (int8_t)(knobSteps + step[(last << 2) | now]);
    last = now;
}

int rt950_knobTurns(void)
{
    int turns = knobSteps / 2;
    if (turns != 0) {
        uint32_t primask;
        __asm__ volatile("mrs %0, primask\n cpsid i" : "=r"(primask));
        knobSteps = (int8_t)(knobSteps - turns * 2);
        __asm__ volatile("msr primask, %0" ::"r"(primask));
    }
    return turns;
}
