/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <string.h>
#include "interfaces/audio.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"
#include "core/audio_path.h"
#include "core/fm_data.h"
#include "core/state.h"
#include "at32f403a.h"
#include "hwconfig.h"
#include "leak_cancel.h"

/*
 * Received audio goes from the BK4829s to the speaker amplifier by itself:
 * connecting them is turning on the chip's audio output and the amplifier.
 * Beeps and decoded speech come from the DAC on PA4, into the same amplifier.
 *
 * The same audio is on PA2, ADC1 channel 2, for the digital modes: TMR4 paces
 * the samples and DMA1 channel 1 stores them. While decoded speech plays, the
 * amplifier has that raw audio on its input too; whether the board can keep
 * it off the speaker has not been worked out on a radio.
 *
 * Streams are followed by the DMAs' half and full flags, looked at each
 * millisecond: no interrupts.
 */

static const struct gpioPin amp1 = { &GpioB, 8 };
static const struct gpioPin amp2 = { &GpioE, 4 };

extern const struct audioDriver adcDriver, dacDriver, dataDriver;
#ifdef CONFIG_DMR_TX_ROSA
#include "dmr_rosa_mic.h"
#endif
#ifdef CONFIG_DMR_TX_SYNTH
extern const struct audioDriver synthDriver; /* radio_rt950.cpp */
#endif

/* As many as audio_stream.c goes through */
const struct audioDevice outputDevices[] = {
    { &dacDriver, 0, 0, SINK_SPK },
#if defined(CONFIG_DMR_TX_SYNTH)
    { &synthDriver, 0, 0, SINK_RTX },
#elif defined(CONFIG_DMR_TX)
    { &dataDriver, 0, 0, SINK_RTX },
#else
    { NULL, 0, 0, SINK_RTX },
#endif
    { NULL, 0, 0, SINK_MCU },
};
const struct audioDevice inputDevices[] = {
    { &adcDriver, 0, 0, SOURCE_RTX },
#ifdef CONFIG_DMR_TX_SYNTH
    /* The same converter: the chip that is not transmitting has it */
    { &adcDriver, 0, 0, SOURCE_MIC },
#else
    { NULL, 0, 0, SOURCE_MIC },
#endif
    { NULL, 0, 0, SOURCE_MCU },
};

static volatile bool amplifierOn;

static volatile bool speakerMic; /* One is plugged in */
static volatile bool dataLine;   /* The DAC modulates the transmitter */
/* PC12 high: DAC channel 1 to the transmitting chip's microphone input */
static const struct gpioPin dataPath = { &GpioC, 12 };
/* PE1: high for what a speaker microphone needs */
static const struct gpioPin plugPath = { &GpioE, 1 };

void rt950_amplifier(bool rx, bool beep)
{
    amplifierOn = rx || beep;
    /* PB8 stays high with a speaker microphone in, as Radtel's; and while
     * sending data, to keep the radio's own microphone out */
#ifdef CONFIG_DMR_TX_ROSA
    /* Rosa's way sends the radio's own microphone: PB8 low while sending */
    if (amplifierOn || (speakerMic && !dataLine))
#else
    if (amplifierOn || speakerMic || dataLine)
#endif
        gpioPin_set(&amp1);
    else
        gpioPin_clear(&amp1);
    if (amplifierOn)
        gpioPin_set(&amp2);
    else
        gpioPin_clear(&amp2);
}

bool rt950_amplifierOn(void)
{
    return amplifierOn;
}

/* Received audio to the speaker, a beep or speech to it, and received audio
 * to the ADC alone or as well */
static bool rxOn, beepOn, speechOn, adcOn;
static volatile bool sending; /* Its microphone is heard: no speaker */

static void amplifier(void)
{
    rt950_amplifier(rxOn && !sending, (beepOn || speechOn) && !sending);
}

/* While sending, radio_enableTx() has PE1: low for the radio's own PTT */
static void plugPathSet(void)
{
    if (sending)
        return;
    if (speakerMic)
        gpioPin_set(&plugPath);
    else
        gpioPin_clear(&plugPath);
}

void rt950_audioSending(bool on)
{
    sending = on;
    plugPathSet();
    amplifier();
}

void rt950_dataLine(bool on)
{
    dataLine = on;
    if (on)
        gpioPin_set(&dataPath);
    else
        gpioPin_clear(&dataPath);
    amplifier();
}

void rt950_speakerMic(bool in)
{
    speakerMic = in;
    plugPathSet();
    amplifier();
}

/* DAC channel 1 on, without its output buffer; and a sample from DMA at each
 * overflow of TMR6. Channel 2, the transmit amplifier's drive, is on in both:
 * the register is written whole, and that one must not change under it */
#define DAC_ON (3u | (1u << 16))
#define DAC_PACED (DAC_ON | (1u << 2) | (1u << 12))

#ifdef CONFIG_DMR_TX_ROSA
static bool micArmed; /* dacRun() is to start the microphone's capture */
#endif

/** Play a buffer of 12 bit samples round and round, TMR6 at `reload` */
static void dacRun(const uint16_t *samples, uint32_t n, uint32_t reload)
{
    uint32_t paced = DAC_PACED;
    DMA2_C3CTRL = 0;
    DMA2_CLR = 0xFu << 8;
    DMA2_C3PADDR = (uint32_t)&DAC_D1DTH12R;
    DMA2_C3MADDR = (uint32_t)samples;
    DMA2_C3DTCNT = n;
    /* From memory, round and round, 16 bits each side */
    DMA2_C3CTRL = (1u << 4) | (1u << 5) | (1u << 7) | (1u << 8) | (1u << 10)
                | 1u;
#ifdef CONFIG_DMR_TX_ROSA
    const bool mic = micArmed;
    micArmed = false;
    if (mic)
        paced &= ~2u; /* The DAC's buffer on, as the echo was measured */
#endif
    DAC_CTRL = paced;
    TMR6->ctrl1 = 0;
    TMR6->div = 0;
    TMR6->pr = reload - 1;
    TMR6->ctrl2 = 2u << 4; /* Its overflow triggers the DAC */
    TMR6->swevt = 1;
#ifdef CONFIG_DMR_TX_ROSA
    if (mic)
        TMR4->ctrl1 = 1; /* The microphone's clock, started with the DAC's */
#endif
    TMR6->ctrl1 = 1;
}

static void dacHalt(void)
{
    TMR6->ctrl1 = 0;
    DMA2_C3CTRL = 0;
    DAC_CTRL = DAC_ON;
    DAC_D1DTH12R = 2048;
}

void audio_init()
{
    /* DAC channel 1 at half scale, so that a beep starts without a click */
    gpioDev_setMode(&GpioA, 4, ANALOG);
    DAC_D2DTH8R = 0;
    DAC_CTRL = DAC_ON;
    DAC_D1DTH12R = 2048;
    gpioDev_setMode(&GpioA, 2, ANALOG);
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
        amplifier();
    } else if (source == SOURCE_RTX && sink == SINK_MCU) {
        adcOn = true;
        radio_enableAfOutput();
    }
}

void audio_disconnect(const enum AudioSource source, const enum AudioSink sink)
{
    if (source == SOURCE_RTX && sink == SINK_SPK) {
        rxOn = false;
        amplifier();
        if (!adcOn)
            radio_disableAfOutput();
        else
            radio_enableAfOutput(); /* Off for the second receiver, maybe */
    } else if (source == SOURCE_RTX && sink == SINK_MCU) {
        adcOn = false;
        if (!rxOn)
            radio_disableAfOutput();
    }
}

bool audio_checkPathCompatibility(const enum AudioSource p1Source,
                                  const enum AudioSink p1Sink,
                                  const enum AudioSource p2Source,
                                  const enum AudioSink p2Sink)
{
    /* What is received, to the speaker and to be decoded */
    if (p1Source == SOURCE_RTX && p2Source == SOURCE_RTX)
        return p1Sink != p2Sink;
#ifdef CONFIG_DMR_TX_SYNTH
    /* Sending speech: the microphone in, the modulator out */
    if ((p1Source == SOURCE_MIC && p1Sink == SINK_MCU && p2Source == SOURCE_MCU
         && p2Sink == SINK_RTX)
        || (p2Source == SOURCE_MIC && p2Sink == SINK_MCU
            && p1Source == SOURCE_MCU && p1Sink == SINK_RTX))
        return true;
#endif
#if defined(CONFIG_M17) && !defined(CONFIG_M17_RX_ONLY)
    /* Sending M17: Codec2's microphone path and the modulator's */
    if ((p1Source == SOURCE_MIC && p1Sink == SINK_MCU && p2Source == SOURCE_MCU
         && p2Sink == SINK_RTX)
        || (p2Source == SOURCE_MIC && p2Sink == SINK_MCU
            && p1Source == SOURCE_MCU && p1Sink == SINK_RTX))
        return true;
#endif
    /* Decoding what is received, and playing it */
    return (p1Source != p2Source) && (p1Sink != p2Sink)
        && (p1Source == SOURCE_RTX || p2Source == SOURCE_RTX)
        && (p1Sink == SINK_MCU || p2Sink == SINK_MCU);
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
    if (rxOn || speechOn || sending)
        return;
    int level = loud ? 1200 : 300;
    for (int i = 0; i < SINE_LEN; i++)
        wave[i] = (uint16_t)(2048 + sine[i] * level / 1000);
    const uint32_t reload = TIMER_HZ / ((uint32_t)freq * SINE_LEN);
    if (beepOn) {
        TMR6->pr = reload - 1;
        return;
    }

    beepOn = true;
    /* FM's noise is only for the data receiver: not into the beep */
    if (adcOn && !rxOn && fmData_running())
        radio_disableAfOutput();
    amplifier();
    dacRun(wave, SINE_LEN, reload);
}

void platform_beepStop()
{
    if (!beepOn)
        return;
    dacHalt();
    beepOn = false;
    amplifier();
    if (adcOn && !rxOn && fmData_running())
        radio_enableAfOutput();
}

#ifdef CONFIG_DMR_TX_ROSA
/*
 * A DMR call as Rosa sends it: the DAC modulates at 24 kHz while the chip
 * that does not transmit brings the microphone to PA2, read at 8 kHz on a
 * clock started with the DAC's. Both run in rings here; what was sent is kept
 * to be taken out of what was read (dmr_rosa_mic.c).
 */
#define MIC_RING 640  /* 80 ms at 8 kHz */
#define REF_RING 2048 /* 85 ms at 24 kHz */
/* The extra memory is full: the microphone's ring has room beside the speech
 * encoder, what was sent beside the modulator's samples (rt950.ld) */
static uint16_t micRing[MIC_RING] __attribute__((section(".bss.extra.txenc")));
static int16_t refRing[REF_RING] __attribute__((section(".bss.extra.txstack")));
#if defined(CONFIG_M17) && !defined(CONFIG_M17_RX_ONLY)
/* M17's memory lies over DMR's: its own rings, and whose turn it is */
bool rt950_radioIsM17(void);
static uint16_t micRingM17[MIC_RING] __attribute__((section(".bss.extra.m17")));
static int16_t refRingM17[REF_RING] __attribute__((section(".bss.extra.m17")));
static uint16_t *micBuf = micRing;
static int16_t *refBuf = refRing;
#else
#define micBuf micRing
#define refBuf refRing
#endif
static struct rosaMic rosaState;
static volatile uint32_t micStored; /* Samples read since the call began */
static uint32_t micLast;            /* The ring's place at the last count */
static uint32_t micTaken;
static volatile bool micOn;

/* What the DMA has stored so far: counted at least every ring's length, as
 * the DAC's halves do */
static void micCount(void)
{
    uint32_t mask;
    __asm__ volatile("mrs %0, primask\n cpsid i" : "=r"(mask));
    if (micOn) {
        const uint32_t at = (MIC_RING - DMA1_C1DTCNT) % MIC_RING;
        micStored += (at + MIC_RING - micLast) % MIC_RING;
        micLast = at;
    }
    __asm__ volatile("msr primask, %0" ::"r"(mask));
}

static void micArm(void);
static void micDisarm(void);

bool rt950_rosaMicRead(int16_t *pcm)
{
    if (!micOn)
        return false;
    micCount();
    if (micStored - micTaken < ROSA_MIC_FRAME)
        return false;
    /* Too far behind, and what was sent then is gone: on to the newest */
    if (micStored - micTaken > MIC_RING - 2 * ROSA_MIC_FRAME) {
        micTaken = micStored - micStored % ROSA_MIC_FRAME - ROSA_MIC_FRAME;
        rosaState.echoValid = false;
    }
    /* On the caller's stack: the speech encoder's, which is far deeper in
     * its own calls, made after this returns */
    int16_t refFrame[ROSA_MIC_REF];
    uint16_t adc[ROSA_MIC_FRAME];
    const uint32_t from = 3 * micTaken - ROSA_MIC_PAST;
    for (unsigned i = 0; i < ROSA_MIC_REF; i++)
        refFrame[i] = (3 * micTaken + i < ROSA_MIC_PAST)
                          ? 0
                          : refBuf[(from + i) % REF_RING];
    for (unsigned i = 0; i < ROSA_MIC_FRAME; i++)
        adc[i] = micBuf[(micTaken + i) % MIC_RING];
    rosaMic_frame(&rosaState, refFrame, adc, pcm);
    micTaken += ROSA_MIC_FRAME;
    return true;
}
#endif

/* ---- Streams ---- */

/*
 * A buffer that a DMA goes round: which half it is in, from its half and full
 * flags (bits 2 and 1 of its channel's four).
 */
struct ring {
    volatile uint32_t *sts, *clr;
    uint8_t shift;
    bool second; /* The half that ends next is the second */
    bool lost;   /* The last sync came too late */
    volatile uint32_t run; /* Counts the streams started and stopped */
};

/**
 * Until the DMA leaves the half it is in, or until the stream that waits is
 * no longer the ring's: another thread may have taken it over meanwhile.
 * @return false if that was missed, or in that case.
 */
static bool ringSync(struct ring *r)
{
    const uint32_t run = r->run;
    const uint32_t ends = (r->second ? 2u : 4u) << r->shift;
    const uint32_t other = (r->second ? 4u : 2u) << r->shift;
    if (*r->sts & ends && *r->sts & other) {
        /* Both halves went by: from here on, whichever is next */
        *r->clr = 0xFu << r->shift;
        r->lost = true;
        return false;
    }
    while (!(*r->sts & ends)) {
        if (r->lost && (*r->sts & other)) {
            r->second = !r->second;
            break;
        }
        sleepFor(0, 1);
        if (r->run != run)
            return false;
    }
    r->lost = false;
    *r->clr = ((r->second ? 2u : 4u) | 1u) << r->shift;
    r->second = !r->second;
    return true;
}

static struct ring in = { &DMA1_STS, &DMA1_CLR, 0, false, false, 0 };
static struct ring out = { &DMA2_STS, &DMA2_CLR, 8, false, false, 0 };

/** The converter, its DMA and TMR4 ready to read PA2 round `buffer`; the
 * timer is not started */
static void adcArm(const void *buffer, uint32_t size, uint32_t rate)
{
    ADC1_SPT2 = (7u << 3) | (3u << 6);
    ADC1_OSQ1 = 0;
    ADC1_OSQ3 = 2;
    uint32_t mask;
    __asm__ volatile("mrs %0, primask\n cpsid i" : "=r"(mask));
    ADC1_CTRL2 = (ADC1_CTRL2 & ~(7u << 17)) | (5u << 17) | (1u << 20)
               | (1u << 8);
    __asm__ volatile("msr primask, %0" ::"r"(mask));

    TMR4->ctrl1 = 0;
    DMA1_C1CTRL = 0;
    DMA1_CLR = 0xF;
    DMA1_C1PADDR = (uint32_t)&ADC1_ODT;
    DMA1_C1MADDR = (uint32_t)buffer;
    DMA1_C1DTCNT = size;
    /* To memory, round and round, 16 bits each side, high priority */
    DMA1_C1CTRL = (1u << 5) | (1u << 7) | (1u << 8) | (1u << 10) | (2u << 12)
                | 1u;

    TMR4->div = 0;
    TMR4->pr = TIMER_HZ / rate - 1;
    TMR4->c4dt = TIMER_HZ / rate / 2;
    TMR4->cm2 = 6u << 12; /* PWM */
    TMR4->cctrl = 1u << 12;
    TMR4->swevt = 1;
}

static int adcStart(const uint8_t instance, const void *config,
                    struct streamCtx *ctx)
{
    (void)instance;
    (void)config;
    if (ctx->running || ctx->bufMode != BUF_CIRC_DOUBLE)
        return -EINVAL;
    ctx->running = 1;

    /* Channel 2 sampled for 28.5 cycles, at each edge of TMR4's channel 4;
     * channel 1, the battery, as it was */
    adcArm(ctx->buffer, ctx->bufSize, ctx->sampleRate);
    in.run++;
    in.second = false;
    in.lost = false;
    TMR4->ctrl1 = 1;
    return 0;
}

/* The DAC's stream, further down */
static void leakRemove(stream_sample_t *data, size_t n, size_t first,
                       size_t size);

static int adcData(struct streamCtx *ctx, stream_sample_t **buf)
{
    /* The half just stored: the one before the one that ends next */
    const size_t half = ctx->bufSize / 2;
    stream_sample_t *p = ctx->buffer + (in.second ? 0 : half);
    /* 12 bits to 16, about the middle */
    for (size_t i = 0; i < half; i++)
        p[i] = (stream_sample_t)(((int)(uint16_t)p[i] - 2048) * 16);
    leakRemove(p, half, (size_t)(p - ctx->buffer), ctx->bufSize);
    *buf = p;
    return (int)half;
}

static int adcSync(struct streamCtx *ctx, uint8_t dirty)
{
    (void)dirty;
    if (!ctx->running)
        return -1;
    return ringSync(&in) ? 0 : -1;
}

static void adcStop(struct streamCtx *ctx)
{
    in.run++;
    TMR4->ctrl1 = 0;
    DMA1_C1CTRL = 0;
    uint32_t mask;
    __asm__ volatile("mrs %0, primask\n cpsid i" : "=r"(mask));
    ADC1_CTRL2 &= ~((1u << 20) | (1u << 8));
    __asm__ volatile("msr primask, %0" ::"r"(mask));
    ctx->running = 0;
}

#ifdef CONFIG_DMR_TX_ROSA
static void micArm(void)
{
    rosaMic_start(&rosaState);
    micStored = micLast = micTaken = 0;
#if defined(CONFIG_M17) && !defined(CONFIG_M17_RX_ONLY)
    micBuf = rt950_radioIsM17() ? micRingM17 : micRing;
    refBuf = rt950_radioIsM17() ? refRingM17 : refRing;
#endif
    adcArm(micBuf, MIC_RING, 8000);
    micOn = true;
}

static void micDisarm(void)
{
    micOn = false;
    TMR4->ctrl1 = 0;
    DMA1_C1CTRL = 0;
    uint32_t mask;
    __asm__ volatile("mrs %0, primask\n cpsid i" : "=r"(mask));
    ADC1_CTRL2 &= ~((1u << 20) | (1u << 8));
    __asm__ volatile("msr primask, %0" ::"r"(mask));
}
#endif

const struct audioDriver adcDriver = {
    .start = adcStart,
    .data = adcData,
    .sync = adcSync,
    .stop = adcStop,
    .terminate = adcStop,
};

/*
 * The DAC's stream. A buffer of signed samples at 8 kHz, as decoders give
 * them; the DAC takes 12 bits about the middle, at 48 kHz, with a filter
 * between the two: a straight line from sample to sample left the speech's
 * mirror image above 4 kHz, which sounds metallic. DMA goes round a buffer of
 * its own, OUT_HALF samples a half, filled from the stream's as it goes.
 */
#define OUT_UP 6
#define OUT_TAPS 16
#define OUT_HALF 384 /* 8 ms */
static uint16_t dacBuf[2 * OUT_HALF];
/* A low-pass of 96 taps at 48 kHz, 3.7 kHz, Kaiser 6, in its OUT_UP phases:
 * each adds up to 32768 */
static const int16_t upsample[OUT_UP][OUT_TAPS] = {
    { -17, 97, -292, 652, -1210, 1980, -3025, 5040,
      29991, -60, -937, 985, -756, 469, -231, 82 },
    { -14, 87, -286, 703, -1446, 2674, -4847, 11129,
      27629, -3671, 934, -39, -225, 224, -136, 52 },
    { -2, 42, -193, 572, -1348, 2816, -5861, 17478,
      23247, -5579, 2241, -865, 249, -15, -36, 22 },
    { 22, -36, -15, 249, -865, 2241, -5579, 23247,
      17478, -5861, 2816, -1348, 572, -193, 42, -2 },
    { 52, -136, 224, -225, -39, 934, -3671, 27629,
      11129, -4847, 2674, -1446, 703, -286, 87, -14 },
    { 82, -231, 469, -756, 985, -937, -60, 29991,
      5040, -3025, 1980, -1210, 652, -292, 97, -17 },
};
/* What was sent to the speaker, to take it back out of what is received */
#ifdef CONFIG_LEAK_CANCEL
static struct leakCancel leak;
#endif

static struct {
    struct streamCtx *ctx;
    uint32_t written; /* Samples put in dacBuf since the start */
    bool data;        /* 48 kHz to the transmitter, not speech */
    int32_t last;     /* The data's sample before this one */
    size_t pos;    /* In the stream's buffer, in samples */
    int16_t past[2 * OUT_TAPS]; /* The last OUT_TAPS samples, twice over */
    unsigned at;   /* The oldest of them */
    int32_t gain;  /* Settings > Speaker boost, in halves */
} play;

/** Fill a half of the DAC's buffer. @return true past the stream's half. */
__attribute__((optimize("O2"))) static bool dacFill(uint16_t *to)
{
    const size_t half = play.ctx->bufSize / 2;
    const size_t before = play.pos / half;
    play.written += OUT_HALF;
#ifdef CONFIG_DMR_TX_ROSA
    if (play.data) {
        /*
         * Rosa's levels, at 24 kHz: every other sample of the stream, the
         * chip's roll-off near 168 Hz taken out ahead, inverted, and its
         * calibrated gain (45 of 5000, the DAC's buffer on)
         */
        static int32_t low;
        const uint32_t first = play.written - OUT_HALF;
        if (first == 0)
            low = 0;
        for (size_t i = 0; i < OUT_HALF; i++) {
            const int32_t v = play.ctx->buffer[play.pos];
            play.pos = (play.pos + 2) % play.ctx->bufSize;
            const int32_t high = v + 22 * (v - play.last);
            play.last = v;
            low += (high - low) / 256;
            int32_t y = 2048 - (high + 9 * low / 4) * 45 / 5000;
            y = (y < 0) ? 0 : (y > 4095) ? 4095 : y;
            to[i] = (uint16_t)y;
            refBuf[(first + i) % REF_RING] = (int16_t)(y - 2048);
        }
        micCount();
        return play.pos / half != before;
    }
#elif defined(CONFIG_DMR_TX)
    if (play.data) {
        /* As it is, at 48 kHz, but for the roll-off of the chip's microphone
         * input near 168 Hz, taken out ahead: 8 (v - 0.97825 v'), then 12
         * bits about the middle */
        for (size_t i = 0; i < OUT_HALF; i++) {
            const int32_t v = play.ctx->buffer[play.pos];
            if (++play.pos == play.ctx->bufSize)
                play.pos = 0;
            int32_t y = 8 * v - (8 * 32056 * play.last >> 15);
            play.last = v;
            y = (y > INT16_MAX) ? INT16_MAX : (y < INT16_MIN) ? INT16_MIN : y;
            to[i] = (uint16_t)(2048 + (y >> 4));
        }
        return play.pos / half != before;
    }
#endif
    for (size_t i = 0; i < OUT_HALF; i += OUT_UP) {
        int32_t next = play.ctx->buffer[play.pos] * play.gain / 2;
        next = (next > INT16_MAX) ? INT16_MAX
             : (next < INT16_MIN) ? INT16_MIN : next;
        if (++play.pos == play.ctx->bufSize)
            play.pos = 0;
#ifdef CONFIG_LEAK_CANCEL
        leak_sent(&leak, (int16_t)next);
#endif
        play.past[play.at] = play.past[play.at + OUT_TAPS] = (int16_t)next;
        play.at = (play.at + 1) % OUT_TAPS;
        const int16_t *newest = &play.past[play.at + OUT_TAPS - 1];
        for (int k = 0; k < OUT_UP; k++) {
            int32_t v = 1 << 18;
            for (int t = 0; t < OUT_TAPS; t++)
                v += upsample[k][t] * newest[-t];
            v = 2048 + (v >> 19); /* 15 bits of the filter, 4 of the DAC */
            *to++ = (uint16_t)(v < 0 ? 0 : v > 4095 ? 4095 : v);
        }
    }
    return play.pos / half != before;
}

/*
 * Take what the speaker played out of a block just received: `size` samples
 * in the converter's buffer, this block at `first`.
 */
static void leakRemove(stream_sample_t *data, size_t n, size_t first,
                       size_t size)
{
#ifdef CONFIG_LEAK_CANCEL
    if (!speechOn || play.data)
        return;
    uint32_t mask;
    __asm__ volatile("mrs %0, primask\n cpsid i" : "=r"(mask));
    const uint32_t written = play.written;
    const uint32_t read = 2 * OUT_HALF - DMA2_C3DTCNT;
    const uint32_t stored = size - DMA1_C1DTCNT;
    __asm__ volatile("msr primask, %0" ::"r"(mask));
    /* The DAC's sample now playing, and how long ago data[0] was stored */
    const uint32_t unread =
        (written - read + 2 * OUT_HALF - 1) % (2 * OUT_HALF) + 1;
    const uint32_t age = (stored + 2 * size - 1 - first) % size;
    leak_cancel(&leak, upsample, data, n,
                (int32_t)(written - unread) - 1 - (int32_t)age);
#else
    (void)data;
    (void)n;
    (void)first;
    (void)size;
#endif
}

static int dacBegin(struct streamCtx *ctx, bool data)
{
    if (ctx->running || ctx->bufMode != BUF_CIRC_DOUBLE
        || ctx->sampleRate * (data ? 1 : OUT_UP) != 48000)
        return -EINVAL;
    platform_beepStop();
    /* Nor into speech, as into a beep */
    if (adcOn && !rxOn && fmData_running())
        radio_disableAfOutput();
    ctx->running = 1;
    play.ctx = ctx;
    play.data = data;
    play.written = 0;
    play.last = 0;
#ifdef CONFIG_LEAK_CANCEL
    leak_start(&leak);
#endif
    play.pos = 0;
    memset(play.past, 0, sizeof(play.past));
    play.at = 0;
    play.gain = 2 + (state.settings.spkBoost % 3);
#ifdef CONFIG_DMR_TX_ROSA
    if (data) {
        micArm();
        micArmed = true;
    }
#endif
    dacFill(dacBuf);
    dacFill(dacBuf + OUT_HALF);

    out.run++;
    out.second = false;
    out.lost = false;
#ifdef CONFIG_DMR_TX_ROSA
    dacRun(dacBuf, 2 * OUT_HALF, TIMER_HZ / (data ? 24000 : 48000));
#else
    dacRun(dacBuf, 2 * OUT_HALF, TIMER_HZ / 48000);
#endif
    speechOn = !data;
    amplifier();
    return 0;
}

static int dacStart(const uint8_t instance, const void *config,
                    struct streamCtx *ctx)
{
    (void)instance;
    (void)config;
    return dacBegin(ctx, false);
}

#ifdef CONFIG_DMR_TX
/* To the transmitter: rt950_dataLine() has the DAC's way there */
static int dataStart(const uint8_t instance, const void *config,
                     struct streamCtx *ctx)
{
    (void)instance;
    (void)config;
    return dacBegin(ctx, true);
}
#endif

static int dacData(struct streamCtx *ctx, stream_sample_t **buf)
{
    /* The half not being read */
    const size_t half = ctx->bufSize / 2;
    *buf = ctx->buffer + ((play.pos < half) ? half : 0);
    return (int)half;
}

static int dacSync(struct streamCtx *ctx, uint8_t dirty)
{
    (void)dirty;
    if (!ctx->running)
        return -1;
    /* Until the reading moves on to the stream's other half */
    const uint32_t run = out.run;
    for (;;) {
        ringSync(&out);
        if (out.run != run)
            return -1;
        if (dacFill(dacBuf + (out.second ? 0 : OUT_HALF)))
            return 0;
    }
}

static void dacStop(struct streamCtx *ctx)
{
    out.run++;
    dacHalt();
#ifdef CONFIG_DMR_TX_ROSA
    if (play.data)
        micDisarm();
#endif
    ctx->running = 0;
    speechOn = false;
    amplifier();
    if (adcOn && !rxOn && fmData_running())
        radio_enableAfOutput();
}

const struct audioDriver dacDriver = {
    .start = dacStart,
    .data = dacData,
    .sync = dacSync,
    .stop = dacStop,
    .terminate = dacStop,
};

#ifdef CONFIG_DMR_TX
const struct audioDriver dataDriver = {
    .start = dataStart,
    .data = dacData,
    .sync = dacSync,
    .stop = dacStop,
    .terminate = dacStop,
};
#endif
