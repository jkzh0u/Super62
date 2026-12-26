/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HWCONFIG_H
#define HWCONFIG_H

#define TARGET_C62

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/pwm.h>

#ifdef __cplusplus
extern "C" {
#endif

#include "drivers/baseband/BK1080.h"
#include "drivers/baseband/BK4819.h"

/*
 * Display properties are encoded in the devicetree
 */
#define DISPLAY DT_CHOSEN(zephyr_display)
#define CONFIG_SCREEN_WIDTH DT_PROP(DISPLAY, width)
#define CONFIG_SCREEN_HEIGHT DT_PROP(DISPLAY, height)

#define CONFIG_PIX_FMT_RGB565

/* Screen has adjustable brightness */
#define CONFIG_SCREEN_BRIGHTNESS

/* Up and down repeat when held (core/input.h) */
#define CONFIG_KEY_REPEAT
/* Shortcut menu drawn as a grid shaped like the keypad */
#define CONFIG_UI_MACRO_GRID
/* FM main screen drawn like the TETRA one (ui_modes.c) */
#define CONFIG_UI_FM_SCREEN
/* Main screens with a status bar on top and the soft keys below */
#define CONFIG_UI_STATUS_BAR
/* FM roger beep, from the BK4819's tone generator */
#define CONFIG_ROGER_BEEP
/* FM DCS codes as well as CTCSS tones */
#define CONFIG_DCS
/* FM fast copy: read a nearby radio's frequency and tone (long *) */
#define CONFIG_FAST_COPY
/* FM spectrum view (side key + 0) */
#define CONFIG_SPECTRUM
/* FM scan of the memory channels or the VFO (long 0) */
#define CONFIG_SCAN
/* ... which looks at the signal strength of many channels a second first
 * (core/scan_look.h) */
#define CONFIG_SCAN_LOOK
/*
 * The volume knob sets the level in hardware: its position cannot be read
 * (platform_getVolumeLevel() is 0), so no volume bar on the main screens
 */
#define CONFIG_VOLUME_NOT_READ

/* Start screen: in place of the OpenRTX logo and the callsign: Super62 */
#define CONFIG_SPLASH_LOGO "S U P E R\n6 2"
#define CONFIG_SPLASH_LINE "jkz :)"

/* Top bar: a wide battery with the charge in it (ui_main.c) */
#define CONFIG_BATTERY_PERCENT_ICON

/* P1 turns the torch (white LED on top) on and off */
#define CONFIG_TORCH

/* MOTOTRBO startup notes in the speaker at power on (core/startup_sound.h) */
#define CONFIG_STARTUP_SOUND

/* The start screen is the animated transit map (ui/boot_splash.h); without
 * it, the badge of ui_main.c or a local splash_image.h */
#define CONFIG_BOOT_SPLASH_MAP

/* FM VOX: transmit while talking, from the microphone level */
#define CONFIG_VOX
/* Two settings bytes left by the AI noise reduction, removed (settings.h) */
#define CONFIG_SETTINGS_NR_GAP
/* Broadcast FM radio, 87.5-108 MHz, on the BK1080 (Menu > FM radio) */
#define CONFIG_BCAST_FM
/* Instant replay of what was received, FM and TETRA (P2), 30 s in PSRAM */
#define CONFIG_REPLAY
#define CONFIG_REPLAY_SECTION ".psram_section"
/* The channel list editor's model (core/chlist_edit.h) lives in PSRAM */
#define CONFIG_CHLIST_EDIT_SECTION ".psram_section"
/* DTMF from the keypad while transmitting in FM */
#define CONFIG_DTMF
/* Beeps on an audio stream of their own (platform_beepStart()) */
#define CONFIG_BEEP_STREAM
/* FM voice scrambler (BK4819 frequency inversion) and voice squelch (VSC):
 * Settings > Radio > Transmit / Sound, both off until chosen */
#define CONFIG_FM_SCRAMBLER
#define CONFIG_FM_VSC
/* Hardware self test (Menu > Self test, selftest_c62.c): a bench tool, only
 * in builds with C62_SELFTEST on */
#ifdef C62_SELFTEST
#define CONFIG_SELFTEST
#endif
/* Menu > Mic test (the microphone level): a bench tool, only in builds with
 * C62_MIC_TEST on */
#ifdef C62_MIC_TEST
#define CONFIG_MIC_TEST
#endif
/* TETRA calls saved on the radio (Menu > Saved calls, CONFIG_TETRA_CALLREC
 * set by the build with the speech decoder): recorded in PSRAM */
#define CONFIG_TETRA_CALLREC_SECTION ".psram_section"
#define CONFIG_TETRA_SPEECH_SECTION ".psram_section"

/*
 * The UI thread's stack and the calls list in PSRAM: the heap in RAM is
 * small
 */
#define CONFIG_UI_STACK_SECTION ".psram_section"
#define CONFIG_UI_CALLS_SECTION ".psram_section"
#define CONFIG_CODEC2_STACK_SECTION ".psram_section"
/* Codec2's state (core/codec2_pool.h) and M17's baseband buffers too: of the
 * heap only about 19 kB is left, and they want 35 and 10 kB */
#define CONFIG_CODEC2_POOL_SECTION ".psram_section"
#define CONFIG_M17_SECTION ".psram_section"
#define CONFIG_DMR_SECTION ".psram_section"
/* The screen's drawing calls for the PC link (graphics.c), in PSRAM */
#define CONFIG_GFX_DISPLAY_LIST
#define CONFIG_GFX_DL_SECTION ".psram_section"

/* Battery type */
#define CONFIG_BAT_LIION
#define CONFIG_BAT_NCELLS 2

#define CONFIG_M17

/*
 * Settings and VFO are saved a few seconds after they change: at power off
 * the supply collapses too fast for a reliable flash write.
 */
#define CONFIG_NVM_SAVE_ON_CHANGE

/* Settings > Radio > Speaker boost: speaker audio x1, x2 or x4 */
#define CONFIG_SPK_BOOST

/*
 * TETRA automatic frequency correction, by fine tuning of the BK4819: the
 * phase error is lowest with the carrier off the nominal frequency (the
 * filters of the flat receive path are not centred), and the crystal error
 * adds to that.
 */
#define CONFIG_TETRA_AFC

/*
 * TETRA mode: starting taps of the demodulator's equalizer, measured on the
 * BK4819 flat RX path (REG_43 0x7e28). They undo the filters' inter-symbol
 * interference; the equalizer keeps adapting from there.
 */
/* clang-format 18 and 21 disagree on this initializer */
/* clang-format off */
#define CONFIG_TETRA_EQ_INIT \
    { 0.007f, -0.004f, 0.036f, -0.185f, 1.149f, -0.187f, 0.033f, -0.001f, 0.0f }
/* clang-format on */

/* TETRA direct mode: radians per unit of audio integrated over a symbol */
#define CONFIG_TETRA_BURST_GAIN 1.9e-5f

/*
 * Microphone audio input, set for C62_ADC_MIC_GAIN_D below: M17's gain while
 * nobody speaks (audio_codec.c)
 */
#define CONFIG_MIC_GAIN 13
/* Settings > Transmit > Mic gain acts on FM too (audio_setFmMicGain()) */
#define CONFIG_FM_MIC_GAIN
/*
 * M17's microphone (audio_codec.c) taken at the codec's 48 kHz and averaged
 * down to 8 kHz by a low-pass FIR: asked for 8 kHz, the audio driver keeps
 * every sixth sample unfiltered, and the sound above 4 kHz folds into the
 * speech
 */
#define CONFIG_MIC_OVERSAMPLE 6

/*
 * CSK6 codec gains in dB, analog (_A) and digital (_D). The TX DAC sets the
 * level into the BK4819 mic input for both FM and M17; never above 0 dB.
 */
#define C62_ADC_MIC_GAIN_A 6
#define C62_ADC_MIC_GAIN_D 10
#define C62_ADC_RX_GAIN_A 6
#define C62_ADC_RX_GAIN_D 20
#define C62_DAC_SPK_GAIN_A -6
#define C62_DAC_SPK_GAIN_D 0
#define C62_DAC_TX_GAIN_A -18
#define C62_DAC_TX_GAIN_D 0

/**
 * BK4819 and BK1080 device instances. Pin numbers must be kept in sync
 * with the board devicetree (gpioa/gpiob nodes).
 */
extern const struct BK4819 c62_bk4819;

/**
 * Set the fine RX tuning offset, added to the channel frequency (Hz, 10 Hz
 * resolution). Retunes at once when receiving.
 */
void c62_setRxOffset(int32_t hz);

/**
 * @return the fine RX tuning offset, Hz.
 */
int32_t c62_getRxOffset(void);

/**
 * TETRA receive: the BK4819 AF RX gain 2 (REG_48<9:4>, 0 to 63, 63 = 0 dB,
 * about 0.5 dB a step), for trying less gain before the codec. Applied now
 * when receiving TETRA, and at each start of receive.
 */
void c62_setTetraRxGain(uint8_t gain2);
uint8_t c62_getTetraRxGain(void);
extern const struct gpioDev c62_bk4819_gpio;
extern const struct BK1080 c62_bk1080;

extern const struct gpio_dt_spec speaker_enable;
extern const struct gpio_dt_spec dtmf_enable;
extern const struct gpio_dt_spec button_ptt;
extern const struct gpio_dt_spec led_white;
extern const struct gpio_dt_spec led_green;
extern const struct gpio_dt_spec led_keyboard;
extern const struct pwm_dt_spec pwm_lcd_backlight;
extern const struct pwm_dt_spec pwm_rf_apc;
extern const struct device *adc_dev;

#ifdef __cplusplus
}
#endif

#endif /* HWCONFIG_H */
