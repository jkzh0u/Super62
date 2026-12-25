/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/audio.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"
#include "core/audio_path.h"
#include "at32f403a.h"
#include "hwconfig.h"

/*
 * Received audio goes from the BK4829s to the speaker amplifier by itself:
 * connecting them is turning on the chip's audio output and the amplifier. Beeps come from the DAC on
 * PA4, into the same amplifier.
 */

static const struct gpioPin amp1 = { &GpioB, 8 };
static const struct gpioPin amp2 = { &GpioE, 4 };

/* No audio streams on this radio yet */
const struct audioDevice outputDevices[] = {
    { NULL, 0, 0, SINK_SPK },
    { NULL, 0, 0, SINK_RTX },
};
const struct audioDevice inputDevices[] = {
    { NULL, 0, 0, SOURCE_MIC },
    { NULL, 0, 0, SOURCE_RTX },
};

void rt950_amplifier(bool rx, bool beep)
{
    if (rx || beep) {
        gpioPin_set(&amp1);
        gpioPin_set(&amp2);
    } else {
        gpioPin_clear(&amp1);
        gpioPin_clear(&amp2);
    }
}

static bool rxOn, beepOn;

void audio_init()
{
    /* DAC channel 1 at half scale, so that a beep starts without a click */
    gpioDev_setMode(&GpioA, 4, ANALOG);
    DAC_CTRL = 1u;
    DAC_D1DTH12R = 2048;
}

void audio_terminate()
{
    rt950_amplifier(false, false);
}

void audio_connect(const enum AudioSource source, const enum AudioSink sink)
{
    if (source == SOURCE_RTX && sink == SINK_SPK) {
        rxOn = true;
        platform_beepStop();
        radio_enableAfOutput();
        rt950_amplifier(rxOn, beepOn);
    }
}

void audio_disconnect(const enum AudioSource source, const enum AudioSink sink)
{
    if (source == SOURCE_RTX && sink == SINK_SPK) {
        rxOn = false;
        rt950_amplifier(rxOn, beepOn);
        radio_disableAfOutput();
    }
}

bool audio_checkPathCompatibility(const enum AudioSource p1Source,
                                  const enum AudioSink p1Sink,
                                  const enum AudioSource p2Source,
                                  const enum AudioSink p2Sink)
{
    (void)p1Source;
    (void)p1Sink;
    (void)p2Source;
    (void)p2Sink;
    return false;
}

/* ---- Beeps: a sine that DMA2 channel 3 feeds the DAC, paced by TMR6 ---- */

#define SINE_LEN 32
/* sin() x 1000 */
static const int16_t sine[SINE_LEN] = {
    0,    195,  383,  556,  707,  831,  924,  981,  1000,  981,  924,
    831,  707,  556,  383,  195,  0,    -195, -383, -556,  -707, -831,
    -924, -981, -1000, -981, -924, -831, -707, -556, -383, -195,
};
static uint16_t wave[SINE_LEN];

void platform_beepStart(uint16_t freq, bool loud)
{
    if (freq == 0) {
        platform_beepStop();
        return;
    }
    /* A beep never covers what is received */
    if (rxOn)
        return;
    int level = loud ? 1200 : 300;
    for (int i = 0; i < SINE_LEN; i++)
        wave[i] = (uint16_t)(2048 + sine[i] * level / 1000);
    TMR6->div = 0;
    TMR6->pr = TIMER_HZ / ((uint32_t)freq * SINE_LEN) - 1;
    if (beepOn)
        return;

    beepOn = true;
    rt950_amplifier(rxOn, beepOn);
    DMA2_C3CTRL = 0;
    DMA2_C3PADDR = (uint32_t)&DAC_D1DTH12R;
    DMA2_C3MADDR = (uint32_t)wave;
    DMA2_C3DTCNT = SINE_LEN;
    /* From memory, round and round, 16 bits each side */
    DMA2_C3CTRL = (1u << 4) | (1u << 5) | (1u << 7) | (1u << 8) | (1u << 10)
                | 1u;
    TMR6->iden = 1u << 8; /* A DMA request each period */
    TMR6->ctrl1 = 1;
}

void platform_beepStop()
{
    if (!beepOn)
        return;
    TMR6->ctrl1 = 0;
    TMR6->iden = 0;
    DMA2_C3CTRL = 0;
    DAC_D1DTH12R = 2048;
    beepOn = false;
    rt950_amplifier(rxOn, beepOn);
}
