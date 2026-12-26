/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <interfaces/platform.h>
#include <interfaces/delays.h>
#include <interfaces/display.h>
#include <interfaces/nvmem.h>
#include <hwconfig.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/logging/log.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/drivers/pinctrl.h>
#include <zephyr/kernel.h>
#include <zephyr/storage/flash_map.h>
#include <math.h>
#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "core/chlist.h"
#ifdef CONFIG_CHLIST_EDIT
#include "drivers/NVM/chlist_store_c62.h"
#endif
#include <interfaces/audio.h>
#include "drivers/audio/csk6_codec.h"
#include "drivers/SPI/spi_zephyr.h"
#include "controller.h"
#ifdef CONFIG_LOG_STORE
#include "drivers/NVM/log_store_c62.h"
#endif
#include "dsp.h"
#ifdef C62_PCLINK_CMD
#include "pclink_c62.h"
#endif

static const hwInfo_t hwInfo = {
    .name = "c62",
    .hw_version = 0,
    .uhf_band = 1,
    .vhf_band = 1,
    .uhf_maxFreq = 480,
    .uhf_minFreq = 400,
    .vhf_maxFreq = 174,
    .vhf_minFreq = 137,
};

// ADC
#define ADC_RAW_CHARGING_THRESHOLD 2100
static int32_t adc_vref = 0;
static bool is_battery_charging = false;

/**
 * Re-apply the ADC pin configuration, which the DSP firmware overwrites when
 * it starts.
 */
static void battery_restore_pins(void)
{
    struct adc_csk6_cfg {
        uint8_t pin;
        const struct pinctrl_dev_config *pcfg;
    };
    const struct adc_csk6_cfg *config = adc_dev->config;
    pinctrl_apply_state(config->pcfg, PINCTRL_STATE_DEFAULT);
}

static int battery_init(void)
{
    if (!device_is_ready(adc_dev)) {
        printk("ADC device not ready\n");
        return -1;
    }

    battery_restore_pins();

    // Configure ADC channel
    struct adc_channel_cfg channel_cfg = {
        .gain = ADC_GAIN_1,
        .reference = ADC_REF_INTERNAL,
        .channel_id = 2, // ADC2 channel (pin B08)
    };

    int ret = adc_channel_setup(adc_dev, &channel_cfg);
    if (ret < 0) {
        printk("Failed to setup ADC channel: %d\n", ret);
        return -2;
    }

    channel_cfg.channel_id = 1; // ADC1 channel (Charge detection)

    ret = adc_channel_setup(adc_dev, &channel_cfg);
    if (ret < 0) {
        printk("Failed to setup ADC channel: %d\n", ret);
        return -2;
    }

    // Read ADC reference voltage if supported
    adc_vref = adc_ref_internal(adc_dev);

    return 0;
}

#ifdef CONFIG_TETRA_LOG
/* tetra_log_c62.c */
extern void c62_tetraLogInit(void);
#endif

/**
 * Use the channel list image flashed at channel_list_partition, read in
 * place through the memory-mapped flash.
 */
static void channelListInit(void)
{
    const void *image =
        (const void *)(DT_REG_ADDR(DT_NODELABEL(flash0))
                       + FIXED_PARTITION_OFFSET(channel_list_partition));
    size_t size = FIXED_PARTITION_SIZE(channel_list_partition);
#ifdef CONFIG_CHLIST_EDIT
    /* The list edited on the radio, if it was made from this flashed one */
    const void *edited;
    size_t editedSize;
    bool useEdited = (chlistStore_find(&edited, &editedSize) == 0);
    if (useEdited) {
        image = edited;
        size = editedSize;
    }
#endif
    int ret = chlist_open(image, size);

#ifdef CONFIG_CHLIST_EDIT
    if (ret != 0 && useEdited) {
        /* Cannot happen (its CRC was checked): the flashed list then */
        chlistStore_rejected();
        image = (const void *)(DT_REG_ADDR(DT_NODELABEL(flash0))
                               + FIXED_PARTITION_OFFSET(channel_list_partition));
        ret = chlist_open(image, FIXED_PARTITION_SIZE(channel_list_partition));
    }
#endif

    if (ret == 0)
        printk("Channel list: %u channels, %u TETRA names\n",
               (unsigned)chlist_channelCount(), (unsigned)chlist_idCount());
    else if (ret == -1)
        printk("Channel list: none flashed\n");
    else
        printk("Channel list: not used, damaged or other version (%d)\n", ret);
}

/* What starting the DSP gave, for the self test (selftest_c62.c) */
int c62_dspResult = -1;

void platform_init_csk6()
{
#ifdef CONFIG_TETRA_LOG
    c62_tetraLogInit();
#endif

    channelListInit();

    /* Settings and VFO storage, read by state_init() */
    nvm_init();

    // Configure the PTT key as input with pull-up
    gpio_pin_configure_dt(&button_ptt, GPIO_INPUT);
#ifdef C62_PCLINK_CMD
    /* The PTT pad also takes the PC link's commands */
    pclink_padInit();
#endif

    // Configure light pins as outputs and set initial state
    gpio_pin_configure_dt(&led_white, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&led_green, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&led_keyboard, GPIO_OUTPUT_INACTIVE);

    /* Init ADC for Battery reading */
    battery_init();

    /* C62 can boot with power button off when charging.
     * That's why we put a wait here until the power button is switched on.
     */
    do {
        sleepFor(0, 10);
    } while (!platform_pwrButtonStatus());

    // Enable keyboard backlight
    gpio_pin_set_dt(&led_keyboard, 1);

    /* Initialise BK4819 SPI bus and transceiver */
    spiZephyr_init(c62_bk4819.spi);
    bk4819_init(&c62_bk4819);

    /*
     * Start the DSP only now, after the BK4819 microphone input has settled.
     * The battery reading also tells the power knob state, so restore its
     * pins once the DSP is up.
     */
    int ret = lsf_dsp_init();
    if (ret == 0)
        ret = lsf_controller_init();

    c62_dspResult = ret;
    battery_restore_pins();

    /* Initialise audio, which runs on the DSP */
    if (ret == 0)
        audio_init();
    else
        printk("DSP start failed, no audio: %d\n", ret);
}

/** The CSK6's own reboot (csk/soc/arm/csk6/soc.c), see che_restart() */
extern void sys_arch_reboot(int type);

void platform_terminate()
{
#ifdef CONFIG_LOG_STORE
    /* The log's last words, while the supply may still hold */
    logStore_flush();
#endif
    /*
     * On the battery the knob cuts the supply and the radio is off by now.
     * With a charger the MCU stays powered: everything that shows or sends
     * goes off, then a reset, after which platform_init_csk6() waits in the
     * dark for the knob.
     *
     * A bare NVIC_SystemReset() only resets the core: with the flash left in
     * 4-byte addressing the chip did not start again, and the display and
     * keypad stayed lit until the charger was unplugged (GitHub issue 11).
     */
    display_setBacklightLevel(0);
    /* The UI thread may be drawing its last frame */
    sleepFor(0, 60);
    display_setBacklightLevel(0);
    gpio_pin_set_dt(&led_white, 0);
    gpio_pin_set_dt(&led_green, 0);
    sys_arch_reboot(0);
    while (1)
        ;
}

/**
 * Read battery voltage using ADC2 on pin B08
 * @return: Battery voltage in millivolts (mV), or 0 on error
 */
uint16_t platform_getVbat()
{
#define ADC_NUM_CHANNELS 2
    static int16_t adc_raw_buffer[ADC_NUM_CHANNELS];
    static struct adc_sequence sequence = {
        /* individual channels will be added below */
        /* BIT(2) Channel 2 (BAT_DET), BIT(1) Channel 1 (Charge detection) */
        .channels = BIT(2) | BIT(1),
        .buffer = adc_raw_buffer,
        /* buffer size in bytes, not number of samples */
        .buffer_size = sizeof(adc_raw_buffer),
        .resolution = 11, // 11-bit resolution
    };

    // Reset ADC channels to read
    sequence.channels = BIT(1) | BIT(2);

    // Read ADC value
    int ret = adc_read(adc_dev, &sequence);
    if (ret < 0) {
        printk("Failed to read ADC: %d\n", ret);
        return 0;
    }

    if (adc_raw_buffer[0] > ADC_RAW_CHARGING_THRESHOLD) {
        if (!is_battery_charging) {
            is_battery_charging = true;
            printk("\n** Charging started **\n");
        }
    } else {
        if (is_battery_charging) {
            is_battery_charging = false;
            printk("\n** Charging stopped **\n");
        }
    }

    int32_t bat_det_value =
        adc_raw_buffer[1]
        - 2048; // Adjust for 11-bit ADC with bipolar range (-2048 to 2047)
    adc_raw_to_millivolts(adc_vref, ADC_GAIN_1, 11 /* adb resolution */,
                          &bat_det_value);

    // Adapt for voltage divider 200K and 100K
    uint32_t battery_voltage_mv = bat_det_value * 3;

    //printk("Battery: %d mV\n", battery_voltage_mv);
    return (uint16_t)battery_voltage_mv;
}

/* Until when a warning's sound may still be in the microphone's level, a
 * k_uptime_get_32(); its level falls in 0.2 s (csk6_codec.c) */
#define BEEP_VOX_GUARD_MS 300
static volatile bool beepLoudOn;
static volatile uint32_t beepLoudEnd;

uint8_t platform_getMicLevel()
{
    /* A loud beep must not key VOX */
    if (beepLoudOn
        || (beepLoudEnd != 0
            && k_uptime_get_32() - beepLoudEnd < BEEP_VOX_GUARD_MS))
        return 0;
    /* Peak of the microphone, while it is captured: transmitting, or
     * monitored for VOX */
    return csk6codec_getMicLevel();
}

uint8_t platform_getVolumeLevel()
{
    return 0;
}

int8_t platform_getChSelector()
{
    return 0;
}

bool platform_getPttStatus()
{
#ifdef C62_REMOTE
    /* The PTT pad carries the remote control's UART RX */
    return false;
#endif
#ifdef C62_PCLINK_CMD
    /* The computer's PTT, while its audio keeps coming */
    if (pclink_remotePtt())
        return true;
    /* The button, as the pad watcher reads it (2 ms): pressed only when
     * the pad is held low, not when the computer's data goes past */
    return pclink_pttDown();
#endif
    return gpio_pin_get_dt(&button_ptt);
}

bool platform_pwrButtonStatus()
{
    /* Return true if battery voltage is above 3V.
     * If a voltage lower than 3V would be used for comparison,
     * the radio would take longer to detect the power off when
     * the charger is connected.
    */
    return platform_getVbat() > 3000;
}

void platform_ledOn(led_t led)
{
    switch (led) {
        case WHITE:
            gpio_pin_set_dt(&led_white, 1);
            break;
        case GREEN:
            gpio_pin_set_dt(&led_green, 1);
            break;
        case RED:
            // Controlled by PA activation
            break;
        default:
            break;
    }
}

void platform_ledOff(led_t led)
{
    switch (led) {
        case WHITE:
            gpio_pin_set_dt(&led_white, 0);
            break;
        case GREEN:
            gpio_pin_set_dt(&led_green, 0);
            break;
        case RED:
            // Controlled by PA dactivation
            break;
        default:
            break;
    }
}

/* 20 ms at 8 kHz: any multiple of 50 Hz fits in whole cycles */
#define BEEP_RATE 8000
#define BEEP_SAMPLES 160
#define BEEP_LEVEL 2500.0f
/* A warning, about the level of the startup sound: +15 dB, and below full
 * scale with the samples doubled by speaker boost 3 (csk6_codec.c) */
#define BEEP_LEVEL_LOUD 14000.0f
static pathId beepPath = -1;
static streamId beepStream = -1;

void platform_beepStart(uint16_t freq, bool loud)
{
    /*
     * Not from the BK4819: its beeps come out of its AF output, which the
     * speaker mux doesn't select, and BK4819_BeepStart() stops RX until the
     * next retune. A tone of whole cycles goes round in a buffer instead,
     * below a call in priority: with one on the speaker there is no beep,
     * and one starting ends it.
     */
    static stream_sample_t tone[BEEP_SAMPLES]
        __attribute__((section(".psram_section")));

    /* One tone after another goes in the same buffer: closing the path in
     * between would switch the amplifier off and on */
    bool playing = freq != 0 && beepPath >= 0
                && audioPath_getStatus(beepPath) == PATH_OPEN;
    if (!playing) {
        platform_beepStop();
        if (freq == 0)
            return;
        beepPath = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_BEEP);
        if (audioPath_getStatus(beepPath) != PATH_OPEN) {
            beepPath = -1;
            return;
        }
    }
    float level = loud ? BEEP_LEVEL_LOUD : BEEP_LEVEL;
    unsigned cycles = (freq * BEEP_SAMPLES + BEEP_RATE / 2) / BEEP_RATE;
    for (unsigned i = 0; i < BEEP_SAMPLES; i++)
        tone[i] = (stream_sample_t)(level
                * sinf(6.2831853f * (float)((cycles * i) % BEEP_SAMPLES)
                       / BEEP_SAMPLES));
    beepLoudOn = loud;
    if (playing)
        return;
    beepStream = audioStream_start(beepPath, tone, BEEP_SAMPLES, BEEP_RATE,
                                   STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (beepStream < 0) {
        audioPath_release(beepPath);
        beepPath = -1;
        beepLoudOn = false;
    }
}

void platform_beepStop()
{
    if (beepPath < 0)
        return;
    /* With the path taken by a call its stream is over, and the number may
     * be the call's by now */
    if (beepStream >= 0 && audioPath_getStatus(beepPath) == PATH_OPEN)
        audioStream_terminate(beepStream);
    audioPath_release(beepPath);
    beepStream = -1;
    beepPath = -1;
    if (beepLoudOn) {
        beepLoudEnd = k_uptime_get_32();
        beepLoudOn = false;
    }
}

const hwInfo_t *platform_getHwInfo()
{
    return &hwInfo;
}

/*
 * printf without floats (CMakeLists.txt links with --wrap=printf): the
 * vendor flash driver's messages are integers, and newlib's full printf
 * was in the firmware only for them (6.7 kB, 2026-12-20). A %f given to
 * printf on the C62 prints nothing: use snprintf for floats.
 */
#include <stdarg.h>
#include <stdio.h>

int __wrap_printf(const char *fmt, ...);

int __wrap_printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = viprintf(fmt, ap);
    va_end(ap);
    return n;
}
