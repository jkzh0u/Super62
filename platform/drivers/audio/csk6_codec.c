/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <csk6_cm33/include/cache.h>
#include <csk6_cm33/include/venus_ap.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/sys_io.h>
#include <hwconfig.h>
#include "csk6_codec.h"
#include "core/mic_agc.h"
#ifdef C62_PCLINK
#include "pclink_c62.h"
#endif
#include "AudioSystem.h"
#include "AudioTrack.h"
#include "AudioRecord.h"
#ifdef CONFIG_REPLAY
#include "core/replay.h"
#endif
#ifdef CONFIG_FM_VSC
#include "core/vsc.h"
#endif
#ifdef C62_BASEBAND_DUMP
#include "baseband_dump_c62.h"
#endif

/* One worker services the DSP's 48 kHz stereo transport:
 *   capture: microphone left, radio right -> application buffers or FM queues
 *   playback: application buffers or FM queues -> speaker left, radio right
 * Application rates use sample selection/repetition without filtering.
 * Circular streams run continuously; callers process the idle half between
 * boundary notifications. FM routes have no application buffer and use queues.
 */
LOG_MODULE_REGISTER(csk6_codec, LOG_LEVEL_INF);

#define DSP_SAMPLE_RATE 48000
#define CAPTURE_FRAME_SAMPLES (DSP_SAMPLE_RATE / 100)
#define RECORD_CHANNELS (CHANNEL_IN_LEFT | CHANNEL_IN_RIGHT)
/* Capacity per FM output; not a target fill level. */
#define QUEUE_MS 160
#define QUEUE_SAMPLES (DSP_SAMPLE_RATE * QUEUE_MS / MSEC_PER_SEC)
/*
 * FM passthrough jitter buffer. Capture delivers 10 ms frames, playback is
 * paced by the CPU clock: without a margin, a playback frame due just
 * before the next capture frame finds the queue empty and plays silence,
 * which sounds choppy. Start playing once PREFILL is queued, start over
 * after running dry, and trim back to PREFILL when the two clocks have let
 * it grow past HIGH.
 */
#define FM_PREFILL_SAMPLES (DSP_SAMPLE_RATE * 30 / MSEC_PER_SEC)
#define FM_HIGH_SAMPLES (DSP_SAMPLE_RATE * 120 / MSEC_PER_SEC)
/* Allowance for a stalled device, on top of one buffer period */
#define IO_TIMEOUT_MS 1000
/* Added to the drain estimate, which cannot see the DAC */
#define DRAIN_MARGIN_MS 20
#define NO_SOURCE (-1)
/* Above the rtx thread, below the UI: it paces the DSP streams */
#define WORKER_PRIORITY 5
/* Highest speaker boost, settings.spkBoost (0 to 2) */
#define SPK_BOOST_MAX 2

/* Kept queued at the DSP beyond a frame, ms: the worker's jitter */
#define PLAY_MARGIN_MS 6
#define WORKER_STACK_SIZE (48 * 1024)

/* FM passthrough only: bridge separately available capture/playback frames. */
struct sample_queue {
    int16_t samples[QUEUE_SAMPLES];
    size_t head;
    size_t count;
    bool primed; /* FM_PREFILL_SAMPLES were queued: playing */
};

/* The worker continuously traverses the attached application buffer, like
 * DMA. sync() observes half/full boundaries; it does not submit transfers. */
struct endpoint {
    struct streamCtx *ctx;
    size_t position;     /* Next application sample to read or write. */
    uint32_t boundaries; /* Completed halves, or linear completions. */
    uint32_t observed;   /* Last boundary acknowledged by sync(). */
    unsigned int divisor;
    unsigned int channel;
    int error;
    bool input;
    bool busy; /* A sync/stop callback is waiting on this endpoint. */
    bool stop; /* Finish the current output block, then drain. */
};

struct input_state {
    struct endpoint endpoint;
    unsigned int phase;
};

/*
 * Application audio below 48 kHz (8 kHz speech: DMR, TETRA, M17, replay)
 * brought to 48 kHz through a polyphase low-pass filter, cut off at
 * 0.48 of its rate: each sample repeated (as before) left images of the speech
 * above 4 kHz, a harsh edge on the small speaker
 */
#define INTERP_TAPS 16      /* Per output phase */
#define INTERP_MAX_DIV 6    /* 8 kHz */
#define INTERP_CUTOFF 0.48f /* Of the input rate: flat to 3 kHz */

struct output_state {
    struct endpoint endpoint;
    struct sample_queue fm_queue;
    unsigned int phase;
    int64_t deadline;
    bool draining;
    /* Interpolation: the last input samples and the filter of the divisor */
    float hist[INTERP_TAPS];
    unsigned int histPos;
    unsigned int coefDiv;
    float coef[INTERP_MAX_DIV][INTERP_TAPS];
};

/**
 * The interpolation filter for a divisor (output samples per input
 * sample), its phases interleaved: coef[p][k] weighs the input sample k
 * back for output phase p. Windowed sinc, gain the divisor.
 */
static void interp_init(struct output_state *out, unsigned int div)
{
    memset(out->hist, 0, sizeof(out->hist));
    out->histPos = 0;
    out->coefDiv = div;
    if (div < 2 || div > INTERP_MAX_DIV)
        return;

    unsigned int len = INTERP_TAPS * div;
    float fc = INTERP_CUTOFF / (float)div; /* Of the output rate */
    float sum = 0;
    for (unsigned int i = 0; i < len; i++) {
        float t = (float)i - (float)(len - 1) / 2.0f;
        float x = 2.0f * 3.14159265f * fc * t;
        float sinc = (fabsf(x) < 1e-6f) ? 1.0f : sinf(x) / x;
        float w = 0.54f - 0.46f * cosf(2.0f * 3.14159265f * i / (len - 1));
        out->coef[i % div][i / div] = sinc * w;
        sum += sinc * w;
    }
    for (unsigned int p = 0; p < div; p++)
        for (unsigned int k = 0; k < INTERP_TAPS; k++)
            out->coef[p][k] *= (float)div / sum;
}

/** The next output sample of an interpolated stream */
static int16_t interp_sample(struct output_state *out, int16_t in, bool fresh)
{
    unsigned int div = out->coefDiv;
    if (fresh) {
        out->histPos = (out->histPos + 1) % INTERP_TAPS;
        out->hist[out->histPos] = (float)in;
    }
    const float *c = out->coef[out->phase];
    float y = 0;
    for (unsigned int k = 0; k < INTERP_TAPS; k++)
        y += c[k] * out->hist[(out->histPos + INTERP_TAPS - k) % INTERP_TAPS];
    (void)div;
    return (y > 32767.0f) ? 32767 : (y < -32768.0f) ? -32768 : (int16_t)y;
}

static struct input_state inputs[2] __attribute__((section(".psram_section")));
static struct output_state outputs[2]
    __attribute__((section(".psram_section")));
/* Protect routing, endpoint state and worker accesses to application buffers.
 * Callers access only the idle half; they must finish before it becomes active.
 * Condition waits release this mutex so the worker and cancellation can run. */
static K_MUTEX_DEFINE(audio_mutex);
static K_CONDVAR_DEFINE(changed);
static enum { OFF, STARTING, RUNNING, STOPPING } state;
static int init_result;
/* Desired routing, written by board callbacks and applied by the worker. */
static bool input_enabled[2];
static int output_source[2] = { NO_SOURCE, NO_SOURCE };
static bool routes_dirty;
/* Only the worker accesses vendor objects and actual device state. */
static AudioRecord record;
static AudioTrack playback_track;
static bool capture_running;
static bool playback_running;
/* Microphone kept captured without a route (VOX), and its level: the peak
 * of each 10 ms frame, 0 to 255, falling slowly */
static bool mic_monitor;
static volatile uint8_t mic_level;
static int64_t playback_deadline;
static uint32_t playback_fraction;
/* The speaker's DSP FIFO, for the log (csk6codec_speakerStats()) */
static volatile uint32_t spk_underruns; /* Found empty while playing */
/* Speaker boost applied to the DAC (settings.spkBoost), none yet */
static unsigned int spk_boost_set = 0xff;

static volatile uint32_t spk_min_queued = UINT32_MAX; /* Samples */
static volatile uint32_t spk_max_gap; /* Longest between writes, ms */
static int64_t spk_last_write;
static bool spk_written;              /* Since the playback started */
static struct k_thread worker;
/*
 * In PSRAM, and large: the worker also runs the replay recording, fast copy,
 * DTMF and the startup sound, which have only ever run with this much
 */
Z_KERNEL_STACK_DEFINE_IN(worker_stack, WORKER_STACK_SIZE,
                         __attribute__((section(".psram_section"))));

/**
 * Empty an FM queue.
 */
static void queue_reset(struct sample_queue *q)
{
    q->head = q->count = 0;
    q->primed = false;
}

/**
 * Take the oldest sample from a non-empty FM queue.
 */
static int16_t queue_pop(struct sample_queue *q)
{
    int16_t sample = q->samples[q->head];
    q->head = (q->head + 1) % QUEUE_SAMPLES;
    q->count--;
    return sample;
}

/**
 * Append a sample to an FM queue that has room for it.
 */
static void queue_push(struct sample_queue *q, int16_t sample)
{
    q->samples[(q->head + q->count) % QUEUE_SAMPLES] = sample;
    q->count++;
}

/**
 * Fail a stream: wake a waiting caller and stop further buffer transfers.
 */
static void fail_stream(struct endpoint *ep, int error)
{
    ep->error = error;
    if (ep->ctx != NULL)
        ep->ctx->running = 0;
    k_condvar_broadcast(&changed);
}

/**
 * Cancel and detach a stream. Call with audio_mutex held, so no worker
 * access can outlive the detachment.
 */
static void detach(struct endpoint *ep)
{
    fail_stream(ep, -ECANCELED);
    ep->ctx = NULL;
}

/**
 * Count a completed buffer half (or linear buffer) and wake waiting callers.
 */
static void notify_boundary(struct endpoint *ep)
{
    ep->boundaries++;
    k_condvar_broadcast(&changed);
}

/**
 * Check whether an output channel has something to play.
 */
static bool output_enabled(unsigned int channel)
{
    if (output_source[channel] == SOURCE_MCU)
        return outputs[channel].endpoint.ctx != NULL
            && outputs[channel].endpoint.error == 0;
    return output_source[channel] != NO_SOURCE;
}

/**
 * Reload a stream's shared layout, which the DSP can change while it
 * constructs the stream: drop the cached copy, then rebuild the MCU side.
 */
static struct ICStreamShare *refresh_stream_layout(ICStream *stream)
{
    struct ICStreamShare *share = stream->share;
    dcache_invalidate_range((unsigned long)share,
                            (unsigned long)share
                                + IC_DCACHELINE_ROUNDUP_SIZE(sizeof(*share)));
    __DSB();
    ICStream_reconfig(stream);
    return share;
}

/**
 * Bypass ADC HPF2 after each capture start, to keep the received baseband.
 * Venus HAL: ADC01 is the AON codec at 0x46e20000, not CP ADC23. R6 bit 14
 * controls HPF2 for both channels; bit 15 is the separate HPF1. Apply after
 * the synchronous DSP start, which may configure the codec.
 */
static void disable_adc_hpf2(void)
{
    const uintptr_t adc = AON_VAD_BASE + 0x20000;
    uint32_t r5 = sys_read32(adc + 0x14);
    uint32_t before = sys_read32(adc + 0x18);
    /* Only touch an enabled ADC that has been released from reset. */
    if ((r5 & (BIT(7) | BIT(8))) != (BIT(7) | BIT(8))) {
        LOG_ERR("ADC01 HPF2 bypass skipped: inactive R5=%08x R6=%08x", r5,
                before);
        return;
    }
    sys_write32(before & ~BIT(14), adc + 0x18);
    __DSB();
    uint32_t after = sys_read32(adc + 0x18);
    if (after != (before & ~BIT(14)))
        LOG_ERR("ADC01 HPF2 bypass readback mismatch");
}

/**
 * Send a key=value parameter string to the DSP.
 *
 * @param kv: parameters, separated by ';'.
 * @return 0 on success.
 */
static int set_dsp_param(const char *kv)
{
    String8 param;
    String8_ctor_char(&param, kv);
    int ret = AudioSystem_setParameters(0, &param);
    String8_dtor(&param);
    return ret;
}

/**
 * Set the mic (left) and BK4819 RX audio (right) ADC gains from hwconfig.h.
 *
 * @return 0 on success.
 */
static int configure_adc_gain(void)
{
    char kv[128];
    snprintf(kv, sizeof(kv),
             "ADC_PDM_GAIN_A_LEFT=%d;ADC_PDM_GAIN_D_LEFT=%d;"
             "ADC_PDM_GAIN_A_RIGHT=%d;ADC_PDM_GAIN_D_RIGHT=%d",
             C62_ADC_MIC_GAIN_A, C62_ADC_MIC_GAIN_D, C62_ADC_RX_GAIN_A,
             C62_ADC_RX_GAIN_D);
    return set_dsp_param(kv);
}

/**
 * Set the speaker (left) and BK4819 TX (right) DAC gains from hwconfig.h.
 *
 * @return 0 on success.
 */
static int configure_dac_gain(void)
{
    char kv[128];
    snprintf(kv, sizeof(kv),
             "DAC_GAIN_A_LEFT=%d;DAC_GAIN_D_LEFT=%d;"
             "DAC_GAIN_A_RIGHT=%d;DAC_GAIN_D_RIGHT=%d",
             C62_DAC_SPK_GAIN_A, C62_DAC_SPK_GAIN_D, C62_DAC_TX_GAIN_A,
             C62_DAC_TX_GAIN_D);
    return set_dsp_param(kv);
}

/**
 * Set the codec gains and open the 48 kHz capture and playback streams.
 * Worker only; on failure, closes whatever it opened.
 *
 * @return 0 on success.
 */
static int open_dsp(void)
{
    const char *stage = "ADC gain";
    int ret = configure_adc_gain();
    if (ret != 0)
        goto fail;
    /* Set the fixed hardware rate and capture channels before opening streams. */
    stage = "48k ADC/DAC configuration";
    char config[64];
    snprintf(config, sizeof(config), "samplingRate=%u;channels=%u",
             (unsigned int)DSP_SAMPLE_RATE, (unsigned int)RECORD_CHANNELS);
    ret = set_dsp_param(config);
    if (ret != 0)
        goto fail;
    stage = "48k recording constructor";
    ret = AudioRecord_ctor(&record, 0, DSP_SAMPLE_RATE, PCM_16_BIT,
                           RECORD_CHANNELS, CAPTURE_FRAME_SAMPLES, NULL);
    if (ret != 0)
        goto fail;

    /* Refresh the input layout changed by SDK openRecord. */
    stage = "recording buffer layout";
    struct ICStreamShare *share = refresh_stream_layout(record.mICStream);
    if (share->sampleCountPerFrame != record.mCblk->frameCount
        || share->channelCount != record.mCblk->channels
        || share->sampleCountPerFrame <= 0 || share->channelCount < 2) {
        LOG_ERR("DSP input stream configuration mismatch");
        ret = -EINVAL;
        goto fail_record;
    }
    stage = "48k stereo playback constructor";
    ret = AudioTrack_ctor(&playback_track, DSP_SAMPLE_RATE, PCM_16_BIT,
                          CHANNEL_OUT_STEREO, 0, NULL);
    if (ret != 0)
        goto fail_record;
    stage = "stereo playback buffer layout";
    struct ICStreamShare *out = refresh_stream_layout(playback_track.mICStream);
    if (playback_track.mCblk->channels != 2
        || playback_track.mCblk->frameSize != 2 * sizeof(int16_t)
        || out->channelCount != 2 || out->cellSize != sizeof(int16_t)
        || out->sampleCountPerFrame <= 0) {
        printk("C62 DSP output: channels=%d frameSize=%d shared channels=%d "
               "cellSize=%d\n",
               playback_track.mCblk->channels, playback_track.mCblk->frameSize,
               out->channelCount, out->cellSize);
        ret = -ENOTSUP;
        goto fail_playback;
    }
    stage = "DAC gain";
    ret = configure_dac_gain();
    if (ret != 0)
        goto fail_playback;
    spk_boost_set = 0xff; /* The boost is applied again */
    return 0;
fail_playback:
    AudioTrack_dtor(&playback_track);
fail_record:
    AudioRecord_dtor(&record);
fail:
    LOG_ERR("Audio initialization failed at %s: %d", stage, ret);
    return ret;
}

/**
 * Start or stop capture and playback to match the routes and attached
 * streams. Worker only.
 */
static void apply_routes(void)
{
    bool capture = input_enabled[0] || input_enabled[1] || mic_monitor;
    bool playback = false;
    for (unsigned int i = 0; i < 2; i++) {
        capture |= output_source[i] == SOURCE_MIC
                || output_source[i] == SOURCE_RTX;
        playback |= output_enabled(i);
    }
    if (capture != capture_running) {
        if (capture) {
            AudioRecord_start(&record);
            disable_adc_hpf2();
#ifdef C62_BASEBAND_DUMP
            baseband_dump_restart();
#endif
        } else {
            AudioRecord_stop(&record);
            mic_level = 0;
        }
        capture_running = capture;
    }
    if (playback != playback_running) {
        if (playback) {
            AudioTrack_start(&playback_track);
            playback_deadline = k_uptime_get();
            playback_fraction = 0;
            spk_written = false;
        } else {
            AudioTrack_stop(&playback_track);
            AudioTrack_flush(&playback_track);
        }
        playback_running = playback;
    }
    if (routes_dirty) {
        routes_dirty = false;
        k_condvar_broadcast(&changed);
    }
}

#ifdef CONFIG_REPLAY
/* Received FM audio for instant replay: what goes to the speaker, averaged
 * over 6 samples to 8 kHz, handed over 10 ms at a time */
#define REC_DECIMATE (DSP_SAMPLE_RATE / REPLAY_RATE)
#define REC_BLOCK (REPLAY_RATE / 100)
static volatile bool rec_on;
static int32_t rec_sum;
static unsigned int rec_phase;
/* OPMODE_FM of rtx/rtx.h, whose enum clashes with this driver's states */
#define REC_MODE_FM 1
static int16_t rec_buf[REC_BLOCK];
static size_t rec_fill;

static void rec_sample(int16_t sample)
{
    rec_sum += sample;
    if (++rec_phase < REC_DECIMATE)
        return;
    rec_buf[rec_fill++] = (int16_t)(rec_sum / REC_DECIMATE);
    rec_sum = 0;
    rec_phase = 0;
    if (rec_fill == REC_BLOCK) {
        replay_record(REC_MODE_FM, rec_buf, rec_fill);
        rec_fill = 0;
    }
}

void csk6codec_setRxRecord(bool on)
{
    rec_on = on;
}
#endif

#ifdef CONFIG_FM_VSC
/* Voice squelch (core/vsc.h): the received FM audio averaged to 8 kHz is
 * judged; the speaker gets silence (the same number of samples) until it
 * sounds like speech */
#define VSC_DECIMATE (DSP_SAMPLE_RATE / VSC_RATE)
static volatile bool vsc_on;
static bool vsc_active;
static struct vsc vsc_state;
static int32_t vsc_sum;
static unsigned int vsc_phase;

void csk6codec_setVsc(bool on)
{
    vsc_on = on;
}

static int16_t vsc_gate(int16_t sample)
{
    if (!vsc_on) {
        vsc_active = false;
        return sample;
    }
    if (!vsc_active) {
        /* Starts closed */
        vsc_init(&vsc_state);
        vsc_sum = 0;
        vsc_phase = 0;
        vsc_active = true;
    }
    vsc_sum += sample;
    if (++vsc_phase == VSC_DECIMATE) {
        int16_t mean = (int16_t)(vsc_sum / (int32_t)VSC_DECIMATE);
        vsc_feed(&vsc_state, &mean, 1);
        vsc_sum = 0;
        vsc_phase = 0;
    }
    return vsc_isOpen(&vsc_state) ? sample : 0;
}
#endif

/* Settings > Transmit > Mic gain on FM's microphone, 256 for none */
static volatile int32_t fm_mic_gain = 256;

/** Hand a captured sample to the FM outputs taking it from its source */
static void fm_push(unsigned int source, int16_t sample)
{
#ifdef CONFIG_REPLAY
    if (rec_on && source == SOURCE_RTX && output_source[SINK_SPK] == SOURCE_RTX)
        rec_sample(sample);
#endif
#ifdef CONFIG_FM_VSC
    if (source == SOURCE_RTX && output_source[SINK_SPK] == SOURCE_RTX)
        sample = vsc_gate(sample);
    else if (source == SOURCE_RTX)
        vsc_active = false;
#endif
    for (unsigned int sink = 0; sink < 2; sink++) {
        if (output_source[sink] != (int)source)
            continue;
        struct sample_queue *q = &outputs[sink].fm_queue;
        /* On overflow discard the oldest FM sample. */
        if (q->count == QUEUE_SAMPLES)
            queue_pop(q);
        /* VOX and the digital modes read the microphone without this */
        queue_push(q, (source == SOURCE_MIC && sink == SINK_RTX)
                          ? micAgc_fm(sample, fm_mic_gain)
                          : sample);
    }
}

/**
 * Take one capture frame, if any, and hand its samples to the attached
 * input streams and FM queues. AudioRecord_read() can block indefinitely and
 * copies whole frames, so this uses the SDK's stream, channel mapping and
 * cache API directly.
 */
static void capture_frame(void)
{
    ICStream *ic = record.mICStream;
    ICStream_Consumer_fetchRemote(ic);
    if (ICStream_Consumer_isEmpty(ic))
        return;
    void *frame;
    int ret = ICStream_Consumer_acquireFrame(ic, &frame);
    if (ret != IC_OK)
        goto fail;
    const int16_t *samples = frame;
    int mic_peak = 0;
#ifdef C62_BASEBAND_DUMP
    /* Raw 48 kHz radio samples, before any rate selection */
    int16_t dump[64];
    size_t dumped = 0;
#endif
    for (size_t n = 0; n < record.mCblk->frameCount; n++) {
#ifdef C62_BASEBAND_DUMP
        dump[dumped++] = samples[n * ic->share->channelCount
                                 + record.mChannelOutIdx[SOURCE_RTX]];
        if (dumped == ARRAY_SIZE(dump)) {
            baseband_dump_push(dump, dumped);
            dumped = 0;
        }
#endif
        for (unsigned int source = 0; source < 2; source++) {
            int16_t sample = samples[n * ic->share->channelCount
                                     + record.mChannelOutIdx[source]];
            if (source == SOURCE_MIC) {
                int a = (sample < 0) ? -sample : sample;
                if (a > mic_peak)
                    mic_peak = a;
            }
            struct input_state *in = &inputs[source];
            struct endpoint *ep = &in->endpoint;
            /* Select every divisor-th sample directly into the caller's
             * buffer; phase persists across DSP frame boundaries. */
            if (ep->ctx != NULL && ep->ctx->running) {
                if (in->phase == 0) {
                    ep->ctx->buffer[ep->position++] = sample;
                    size_t size = ep->ctx->bufSize;
                    if (ep->position == size) {
                        ep->position = 0;
                        if (ep->ctx->bufMode == BUF_LINEAR)
                            ep->ctx->running = 0;
                        notify_boundary(ep);
                    } else if (ep->ctx->bufMode == BUF_CIRC_DOUBLE
                               && ep->position == size / 2)
                        notify_boundary(ep);
                }
                in->phase = (in->phase + 1) % ep->divisor;
            }
            fm_push(source, sample);
        }
    }
#ifdef C62_BASEBAND_DUMP
    baseband_dump_push(dump, dumped);
#endif
    /* Up at once, down by an eighth a frame: about 0.15 s to fade */
    uint8_t peak = (uint8_t)MIN(mic_peak >> 7, 255);
    uint8_t level = mic_level;
    mic_level = (peak > level) ? peak : (uint8_t)(level - (level + 7) / 8);
    ret = ICStream_Consumer_releaseFrame(ic, frame);
    if (ret == IC_OK)
        ret = ICStream_Consumer_commitRemote(ic);
    if (ret == IC_OK)
        return;
fail:
    for (unsigned int i = 0; i < 2; i++) {
        if (inputs[i].endpoint.ctx != NULL)
            fail_stream(&inputs[i].endpoint, -EIO);
    }
}

/*
 * Where the radio stream's last buffer boundary is at the DAC, for pulsed
 * transmit (csk6codec_txBoundary). The worker notes the boundary while it
 * fills a frame (output_sample); once the frame is queued, the time stamped
 * is that of the boundary sample's end at the DAC, estimated from the FIFO's
 * depth and the track's reported latency.
 */
static bool tx_bound_pending;
static size_t tx_bound_index; /* Of the boundary's sample, in the frame */
static size_t play_index;     /* Sample being made in play_frame() */
static uint32_t tx_bound_cycles;
static int32_t tx_bound_delay_us;
static uint32_t tx_bound_count;

/**
 * Next 48 kHz sample for an output channel. FM samples pass through
 * unchanged; application samples are repeated to reach 48 kHz. TX levels are
 * set by the codec gains in hwconfig.h. Inactive, empty or draining channels
 * play silence.
 *
 * @param channel: SINK_SPK or SINK_RTX.
 * @return the sample.
 */
static int16_t output_sample(unsigned int channel)
{
    struct output_state *out = &outputs[channel];
    struct endpoint *ep = &out->endpoint;
    if (output_source[channel] == NO_SOURCE)
        return 0;
    if (output_source[channel] != SOURCE_MCU) {
        struct sample_queue *q = &out->fm_queue;
        if (!q->primed) {
            if (q->count < FM_PREFILL_SAMPLES)
                return 0;
            q->primed = true;
        }
        if (q->count == 0) {
            q->primed = false;
            return 0;
        }
        return queue_pop(q);
    }
    if (ep->ctx == NULL || !ep->ctx->running || out->draining)
        return 0;
    int16_t sample = ep->ctx->buffer[ep->position];
    if (ep->divisor >= 2 && ep->divisor <= INTERP_MAX_DIV) {
        if (out->coefDiv != ep->divisor)
            interp_init(out, ep->divisor);
        sample = interp_sample(out, sample, out->phase == 0);
    }
    if (++out->phase == ep->divisor) {
        out->phase = 0;
        ep->position++;
        size_t block = ep->ctx->bufSize
                     / (ep->ctx->bufMode == BUF_CIRC_DOUBLE ? 2 : 1);
        if (ep->position % block == 0) {
            if (ep->stop || ep->ctx->bufMode == BUF_LINEAR) {
                out->draining = true;
                out->deadline = 0;
            } else {
                ep->position %= ep->ctx->bufSize;
                notify_boundary(ep);
                if (channel == SINK_RTX) {
                    tx_bound_pending = true;
                    tx_bound_index = play_index;
                }
            }
        }
    }
    return sample;
}

/**
 * Write one stereo frame (speaker left, radio right) to the DSP, paced to
 * the 48 kHz rate.
 */
static void play_frame(void)
{
    bool pending = false;
    for (unsigned int i = 0; i < 2; i++) {
        struct endpoint *ep = &outputs[i].endpoint;
        pending |= outputs[i].fm_queue.count
                || (ep->ctx != NULL && ep->ctx->running
                    && !outputs[i].draining);
    }
    if (!pending || !playback_running)
        return;
    /*
     * Paced by what the DSP holds, not by our clock: a frame whenever less
     * than a frame and PLAY_MARGIN_MS are queued. Paced by k_uptime with the
     * FIFO kept near empty, every late turn of this loop was a gap at the
     * speaker, after the PC link's tap (2026-12-03: DMR and NXDN speech
     * chopped at the speaker, clean at the tap). The queue stays short, so
     * the callers' halves are not consumed ahead of their refill.
     */
    ICStream *pic = playback_track.mICStream;
    ICStream_Producer_fetchRemote(pic);
    const ICStreamFifo *pfifo = &pic->share->fifo;
    size_t queued = (pfifo->size - fifo_avail(pfifo)) / (2 * sizeof(int16_t));
    size_t frame = (size_t)pic->share->sampleCountPerFrame;
    if (spk_written) {
        if (queued == 0)
            spk_underruns++;
        if (queued < spk_min_queued)
            spk_min_queued = (uint32_t)queued;
    }
    if (queued >= frame + PLAY_MARGIN_MS * (DSP_SAMPLE_RATE / 1000))
        return;
    int64_t now = k_uptime_get();
    if (spk_written && (uint32_t)(now - spk_last_write) > spk_max_gap)
        spk_max_gap = (uint32_t)(now - spk_last_write);
    spk_last_write = now;
    spk_written = true;
    AudioTrack_Buffer buffer = { .frameCount = frame };
    if (AudioTrack_obtainBuffer(&playback_track, &buffer, 0) != 0)
        return;
    for (unsigned int i = 0; i < 2; i++) {
        struct sample_queue *q = &outputs[i].fm_queue;
        if (q->count > FM_HIGH_SAMPLES) {
            while (q->count > FM_PREFILL_SAMPLES)
                queue_pop(q);
        }
    }
    /*
     * Speaker boost (settings.spkBoost): 1 is as before; 2 is the speaker
     * DAC's analog gain up 6 dB; 3 is that and the samples doubled, clipped.
     */
    unsigned int boost = audio_speakerBoost();
    if (boost > SPK_BOOST_MAX)
        boost = SPK_BOOST_MAX;
    if (boost != spk_boost_set) {
        char kv[64];
        snprintf(kv, sizeof(kv), "DAC_GAIN_A_LEFT=%d;DAC_GAIN_D_LEFT=%d",
                 C62_DAC_SPK_GAIN_A + ((boost > 0) ? 6 : 0),
                 C62_DAC_SPK_GAIN_D);
        /*
         * No printk() here: it would land in the PC link's framed stream
         * (the listen page heard noise, 2026-12-12)
         */
        if (set_dsp_param(kv) == 0)
            spk_boost_set = boost;
    }
    unsigned int shift = (boost > 1) ? 1 : 0;
    tx_bound_pending = false;
    for (size_t n = 0; n < buffer.frameCount; n++) {
        play_index = n;
        int32_t spk = (int32_t)output_sample(SINK_SPK) * (1 << shift);
        if (spk > INT16_MAX)
            spk = INT16_MAX;
        else if (spk < INT16_MIN)
            spk = INT16_MIN;
        buffer.i16[2 * n] = (int16_t)spk;
        buffer.i16[2 * n + 1] = output_sample(SINK_RTX);
#ifdef C62_PCLINK
        /* The speaker's sound to the PC link, averaged down to 8 kHz */
        static int32_t link_sum;
        static unsigned int link_phase;
        link_sum += buffer.i16[2 * n];
        if (++link_phase == DSP_SAMPLE_RATE / PCLINK_RATE) {
            pclink_pushSample(
                (int16_t)(link_sum / (DSP_SAMPLE_RATE / PCLINK_RATE)));
            link_sum = 0;
            link_phase = 0;
        }
#endif
    }
    /* Always publish a complete frame, padding the final tail with silence. */
    AudioTrack_releaseBuffer(&playback_track, &buffer);
    if (tx_bound_pending) {
        /*
         * The boundary sample is the one at tx_bound_index; the next one
         * (the next period's first) is played once the FIFO's samples ahead
         * of it, then the track's latency, have gone by
         */
        ICStream_Producer_fetchRemote(pic);
        size_t after = (pfifo->size - fifo_avail(pfifo))
                     / (2 * sizeof(int16_t));
        int32_t ahead = (int32_t)after
                      - (int32_t)(buffer.frameCount - tx_bound_index - 1);
        if (ahead < 0)
            ahead = 0;
        tx_bound_cycles = k_cycle_get_32();
        tx_bound_delay_us = (int32_t)((int64_t)ahead * 1000000
                                      / DSP_SAMPLE_RATE)
                          + (int32_t)playback_track.mLatency * 1000;
        tx_bound_count++;
        tx_bound_pending = false;
    }
}

bool csk6codec_txBoundary(uint32_t *cycles, int32_t *delayUs)
{
    bool ok;
    k_mutex_lock(&audio_mutex, K_FOREVER);
    ok = tx_bound_count != 0;
    *cycles = tx_bound_cycles;
    *delayUs = tx_bound_delay_us;
    k_mutex_unlock(&audio_mutex);
    return ok;
}

int32_t csk6codec_txLatencyUs(void)
{
    return (int32_t)playback_track.mLatency * 1000;
}

/**
 * Complete draining outputs once their last samples have played. Publishing
 * the final frame does not mean it reached the DAC, so wait for the queued
 * samples, the DSP latency and a margin. This is an estimate; draining does
 * not read application memory.
 */
static void finish_outputs(void)
{
    for (unsigned int i = 0; i < 2; i++) {
        struct output_state *out = &outputs[i];
        struct endpoint *ep = &out->endpoint;
        if (ep->ctx == NULL || !ep->ctx->running || !out->draining)
            continue;
        if (out->deadline == 0) {
            ICStream_Producer_fetchRemote(playback_track.mICStream);
            const ICStreamFifo *fifo = &playback_track.mICStream->share->fifo;
            size_t frames = (fifo->size - fifo_avail(fifo))
                          / (2 * sizeof(int16_t));
            out->deadline = k_uptime_get()
                          + DIV_ROUND_UP(frames * MSEC_PER_SEC, DSP_SAMPLE_RATE)
                          + playback_track.mLatency + DRAIN_MARGIN_MS;
        } else if (k_uptime_get() >= out->deadline) {
            ep->ctx->running = 0;
            out->draining = false;
            notify_boundary(ep);
        }
    }
}

/* Rounds of the worker, for the self test to see it running */
static volatile uint32_t worker_loops;

uint32_t csk6codec_loops(void)
{
    return worker_loops;
}

int csk6codec_initResult(void)
{
    return init_result;
}

/**
 * Codec worker: opens the DSP streams, then moves samples every millisecond
 * until csk6codec_terminate().
 */
static void audio_worker(void *a, void *b, void *c)
{
    (void)a;
    (void)b;
    (void)c;
    k_mutex_lock(&audio_mutex, K_FOREVER);
    init_result = open_dsp();
    state = init_result == 0 ? RUNNING : OFF;
    k_condvar_broadcast(&changed);
    k_mutex_unlock(&audio_mutex);
    if (init_result != 0)
        return;
    for (;;) {
        k_mutex_lock(&audio_mutex, K_FOREVER);
        if (state == STOPPING)
            break;
        apply_routes();
        if (capture_running)
            capture_frame();
        play_frame();
        finish_outputs();
        worker_loops++;
        k_mutex_unlock(&audio_mutex);
        k_sleep(K_MSEC(1));
    }
    if (capture_running)
        AudioRecord_stop(&record);
    if (playback_running) {
        AudioTrack_stop(&playback_track);
        AudioTrack_flush(&playback_track);
    }
    AudioRecord_dtor(&record);
    AudioTrack_dtor(&playback_track);
    state = OFF;
    k_condvar_broadcast(&changed);
    k_mutex_unlock(&audio_mutex);
}

/* The board serializes init/terminate. Wait for the worker to construct the
 * DSP streams so initialization failures are reported to the board caller. */
int csk6codec_init(void)
{
    k_mutex_lock(&audio_mutex, K_FOREVER);
    if (state != OFF) {
        k_mutex_unlock(&audio_mutex);
        return -EBUSY;
    }
    memset(inputs, 0, sizeof(inputs));
    memset(outputs, 0, sizeof(outputs));
    memset(input_enabled, 0, sizeof(input_enabled));
    for (unsigned int i = 0; i < 2; i++) {
        inputs[i].endpoint.input = true;
        inputs[i].endpoint.channel = outputs[i].endpoint.channel = i;
        output_source[i] = NO_SOURCE;
    }
    capture_running = playback_running = routes_dirty = false;
    state = STARTING;
    k_thread_create(&worker, worker_stack, K_THREAD_STACK_SIZEOF(worker_stack),
                    audio_worker, NULL, NULL, NULL, WORKER_PRIORITY, 0,
                    K_NO_WAIT);
    k_thread_name_set(&worker, "csk6_codec");
    while (state == STARTING)
        k_condvar_wait(&changed, &audio_mutex, K_FOREVER);
    int ret = init_result;
    k_mutex_unlock(&audio_mutex);
    if (ret != 0)
        k_thread_join(&worker, K_FOREVER);
    return ret;
}

void csk6codec_terminate(void)
{
    k_mutex_lock(&audio_mutex, K_FOREVER);
    if (state != RUNNING) {
        k_mutex_unlock(&audio_mutex);
        return;
    }
    state = STOPPING;
    for (unsigned int i = 0; i < 2; i++) {
        detach(&inputs[i].endpoint);
        detach(&outputs[i].endpoint);
    }
    k_mutex_unlock(&audio_mutex);
    k_thread_join(&worker, K_FOREVER);
    k_mutex_lock(&audio_mutex, K_FOREVER);
    /* Let cancelled callbacks return before a later init resets their state. */
    while (inputs[0].endpoint.busy || inputs[1].endpoint.busy
           || outputs[0].endpoint.busy || outputs[1].endpoint.busy)
        k_condvar_wait(&changed, &audio_mutex, K_FOREVER);
    k_mutex_unlock(&audio_mutex);
}

void csk6codec_setRoute(enum AudioSource source, enum AudioSink sink,
                        bool enabled)
{
    if (source > SOURCE_MCU || sink > SINK_MCU)
        return;
    k_mutex_lock(&audio_mutex, K_FOREVER);
    if (state == RUNNING) {
        if (sink == SINK_MCU && source != SOURCE_MCU) {
            input_enabled[source] = enabled;
            if (!enabled) {
                detach(&inputs[source].endpoint);
            }
        } else if (sink != SINK_MCU) {
            output_source[sink] = enabled ? (int)source : NO_SOURCE;
#ifdef CONFIG_FM_VSC
            /* A new call to the speaker: the voice squelch starts closed */
            if (sink == SINK_SPK)
                vsc_active = false;
#endif
            queue_reset(&outputs[sink].fm_queue);
            if (!enabled)
                detach(&outputs[sink].endpoint);
        }
        /* Return only after the worker has applied the device start/stop. */
        routes_dirty = true;
        while (routes_dirty && state == RUNNING)
            k_condvar_wait(&changed, &audio_mutex, K_FOREVER);
    }
    k_mutex_unlock(&audio_mutex);
}

void csk6codec_setMicMonitor(bool on)
{
    k_mutex_lock(&audio_mutex, K_FOREVER);
    mic_monitor = on;
    k_mutex_unlock(&audio_mutex);
}

void csk6codec_setFmMicGain(int8_t steps)
{
    fm_mic_gain = (int32_t)(micAgc_trim(steps) * 256.0f);
}

uint8_t csk6codec_getMicLevel(void)
{
    return mic_level;
}

/**
 * audioDriver start: attach a stream to a channel. Supports 8, 16, 24 and
 * 48 kHz.
 */
static int stream_start(uint8_t channel, const void *config,
                        struct streamCtx *ctx)
{
    if (channel >= 2 || ctx->buffer == NULL || ctx->bufSize == 0
        || (ctx->bufMode != BUF_LINEAR && ctx->bufMode != BUF_CIRC_DOUBLE)
        || (ctx->bufMode == BUF_CIRC_DOUBLE && ctx->bufSize % 2)
        || (ctx->sampleRate != 8000 && ctx->sampleRate != 16000
            && ctx->sampleRate != 24000 && ctx->sampleRate != DSP_SAMPLE_RATE))
        return -EINVAL;
    bool input = *(const bool *)config;
    struct endpoint *ep = input ? &inputs[channel].endpoint :
                                  &outputs[channel].endpoint;
    k_mutex_lock(&audio_mutex, K_FOREVER);
    int ret = 0;
    if (state != RUNNING
        || !(input ? input_enabled[channel] :
                     output_source[channel] == SOURCE_MCU))
        ret = -ENODEV;
    else if (ep->busy || (ep->ctx != NULL && ep->ctx != ctx))
        ret = -EBUSY;
    else {
        /* Preserve input sample-selection phase when rearming a linear read. */
        bool rearm = ep->ctx == ctx && ctx->bufMode == BUF_LINEAR;
        if (rearm && ep->error) {
            ret = ep->error;
        } else {
            ep->ctx = ctx;
            ep->error = 0;
            ep->stop = false;
            ep->position = 0;
            ep->boundaries = ep->observed = 0;
            ep->divisor = DSP_SAMPLE_RATE / ctx->sampleRate;
            if (input) {
                if (!rearm)
                    inputs[channel].phase = 0;
            } else {
                struct output_state *out = &outputs[channel];
                out->phase = 0;
                out->draining = false;
                out->deadline = 0;
                /* Interpolation starts from silence */
                interp_init(out, ep->divisor);
            }
            ctx->priv = ep;
            ctx->running = 1;
        }
    }
    k_mutex_unlock(&audio_mutex);
    return ret;
}

/**
 * audioDriver data: the half (or buffer) the caller may use now.
 */
static int stream_data(struct streamCtx *ctx, stream_sample_t **buffer)
{
    k_mutex_lock(&audio_mutex, K_FOREVER);
    struct endpoint *ep = ctx->priv;
    int count = -EIO;
    *buffer = NULL;
    if (ep != NULL && ep->ctx == ctx && ep->error == 0) {
        count = ctx->bufSize;
        *buffer = ctx->buffer;
        if (ctx->bufMode == BUF_CIRC_DOUBLE) {
            count /= 2;
            /* Initially the second half is idle. After each boundary the
             * completed half is available until the next boundary. */
            if (ep->position < (size_t)count)
                *buffer += count;
        }
    }
    k_mutex_unlock(&audio_mutex);
    return count;
}

/**
 * audioDriver sync: wait for the next buffer boundary.
 */
static int stream_sync(struct streamCtx *ctx, uint8_t dirty)
{
    (void)dirty; /* Samples are converted by the worker as it traverses them. */
    k_mutex_lock(&audio_mutex, K_FOREVER);
    struct endpoint *ep = ctx->priv;
    if (ep == NULL || ep->ctx != ctx || ep->error || ep->busy) {
        k_mutex_unlock(&audio_mutex);
        return -EIO;
    }
    ep->busy = true;
    /* Allow one buffer period plus a bounded margin for a stalled device. */
    int64_t deadline = k_uptime_get() + IO_TIMEOUT_MS
                     + (uint64_t)ctx->bufSize * MSEC_PER_SEC / ctx->sampleRate;
    while (ep->ctx == ctx && ctx->running && ep->error == 0
           && ep->boundaries == ep->observed) {
        int64_t remaining = deadline - k_uptime_get();
        if (remaining <= 0) {
            fail_stream(ep, -ETIMEDOUT);
            break;
        }
        k_condvar_wait(&changed, &audio_mutex, K_MSEC(remaining));
    }
    int ret = ep->ctx == ctx ? ep->error : -ECANCELED;
    if (ret == 0) {
        /*
         * More than one boundary means the caller was late: capture data
         * was overwritten or playback repeated a half. Carry on with the
         * current half, as the DMA drivers do: failing the stream would
         * leave the caller without a buffer.
         */
        if (ep->boundaries == ep->observed)
            ret = -EIO;
        ep->observed = ep->boundaries;
    }
    ep->busy = false;
    k_condvar_broadcast(&changed);
    k_mutex_unlock(&audio_mutex);
    return ret;
}

/**
 * audioDriver terminate: detach the stream at once.
 */
static void stream_terminate(struct streamCtx *ctx)
{
    k_mutex_lock(&audio_mutex, K_FOREVER);
    struct endpoint *ep = ctx->priv;
    if (ep != NULL && ep->ctx == ctx)
        detach(ep);
    k_mutex_unlock(&audio_mutex);
}

/**
 * audioDriver stop: let radio and linear output finish, then detach.
 */
static void stream_stop(struct streamCtx *ctx)
{
    k_mutex_lock(&audio_mutex, K_FOREVER);
    struct endpoint *ep = ctx->priv;
    if (ep != NULL && ep->ctx == ctx) {
        /* Circular speaker streams stop immediately for M17 decoder shutdown.
         * RF output finishes its current half to preserve the last TX frame;
         * linear output finishes its buffer. Both then drain the DSP FIFO.
         * If another callback is already waiting, detach to cancel it. */
        if (!ep->input && ep->error == 0 && !ep->busy
            && (ep->channel == SINK_RTX || ctx->bufMode == BUF_LINEAR)) {
            ep->busy = true;
            ep->stop = true;
            int64_t deadline = k_uptime_get() + IO_TIMEOUT_MS
                             + (uint64_t)ctx->bufSize * MSEC_PER_SEC
                                   / ctx->sampleRate;
            while (ep->ctx == ctx && ctx->running && ep->error == 0) {
                int64_t remaining = deadline - k_uptime_get();
                if (remaining <= 0) {
                    fail_stream(ep, -ETIMEDOUT);
                    break;
                }
                k_condvar_wait(&changed, &audio_mutex, K_MSEC(remaining));
            }
            ep->busy = false;
        }
        if (ep->ctx == ctx)
            detach(ep);
    }
    k_condvar_broadcast(&changed);
    k_mutex_unlock(&audio_mutex);
}

const struct audioDriver csk6_codec_audio_driver = {
    .start = stream_start,
    .data = stream_data,
    .sync = stream_sync,
    .stop = stream_stop,
    .terminate = stream_terminate,
};

void csk6codec_speakerStats(uint32_t *underruns, uint32_t *minQueuedMs,
                            uint32_t *maxGapMs)
{
    *underruns = spk_underruns;
    uint32_t q = spk_min_queued;
    *minQueuedMs = (q == UINT32_MAX) ? 0 : q * 1000 / DSP_SAMPLE_RATE;
    *maxGapMs = spk_max_gap;
    spk_min_queued = UINT32_MAX;
    spk_max_gap = 0;
}
