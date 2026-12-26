/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "interfaces/audio.h"
#include "interfaces/delays.h"
#include "interfaces/nvmem.h"
#include "peripherals/spi.h"
#include "core/audio_path.h"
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
    { { &GpioA, 7 }, false },  { { &GpioC, 5 }, false },
    { { &GpioA, 6 }, false },  /* SI4732 held in reset */
    { { &GpioA, 8 }, true },   /* GPS off */
    { { &GpioB, 9 }, false },  /* Bluetooth off */
};

void platform_init()
{
    /* Ports A to E, pin remapping, ADC1, TMR8; TMR2, TMR4, TMR6, SPI2, DAC;
     * DMA1 and 2 */
    CRM_APB2EN |= (0x1fu << 2) | (1u << 0) | (1u << 9) | (1u << 13);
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
    ADC1_CTRL2 |= 1u << 21;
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
