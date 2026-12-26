/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/state.h"
#include <zephyr/drivers/display.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/drivers/gpio.h>
#include <interfaces/display.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <hwconfig.h>
#include <string.h>
#include <math.h>

#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(display, LOG_LEVEL_DBG);

// ST7735R is a color display using RGB565 format (16 bits per pixel)
#define FB_SIZE (CONFIG_SCREEN_HEIGHT * CONFIG_SCREEN_WIDTH * 2)

static const struct device *displayDev;
static struct display_buffer_descriptor displayBufDesc = {
    .buf_size = FB_SIZE,
    .width = CONFIG_SCREEN_WIDTH,
    .height = CONFIG_SCREEN_HEIGHT,
    .pitch = CONFIG_SCREEN_WIDTH,
};

// Copy of the frame sent to the panel, filled before every transfer, so it
// can live in PSRAM (not zeroed at boot) to save SRAM.
__attribute__((section(".psram_section"))) static uint8_t shadowBuffer[FB_SIZE];

void display_init()
{
    LOG_INF("Display init");
    displayDev = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));

    if (!device_is_ready(displayDev)) {
        LOG_ERR("Display device not ready");
        return;
    }

    // Turn display on
    display_blanking_off(displayDev);
    LOG_INF("Display init done");
}

void display_terminate()
{
    if (displayDev != NULL) {
        display_blanking_on(displayDev);
    }
}

void display_renderRows(uint8_t startRow, uint8_t endRow, void *fb)
{
    if (startRow >= CONFIG_SCREEN_HEIGHT || endRow >= CONFIG_SCREEN_HEIGHT
        || startRow > endRow) {
        return;
    }

    uint8_t *frameBuffer = (uint8_t *)fb;
    uint16_t rowSize = CONFIG_SCREEN_WIDTH * 2; // 2 bytes per pixel
    uint16_t rowCount = endRow - startRow + 1;

    // Set up buffer descriptor for partial update
    struct display_buffer_descriptor bufDesc = {
        .buf_size = rowSize * rowCount,
        .width = CONFIG_SCREEN_WIDTH,
        .height = rowCount,
        .pitch = CONFIG_SCREEN_WIDTH,
    };

    // Calculate start position in buffer
    size_t offset = startRow * rowSize;
    uint8_t *srcPtr = frameBuffer + offset;

    // Byte order swapped, as in display_render()
    const uint16_t *src16 = (const uint16_t *)srcPtr;
    uint16_t *dst16 = (uint16_t *)shadowBuffer;
    for (size_t i = 0; i < (size_t)CONFIG_SCREEN_WIDTH * rowCount; i++) {
        dst16[i] = __builtin_bswap16(src16[i]);
    }

    // Write to display
    display_write(displayDev, 0, startRow, &bufDesc, shadowBuffer);
}

void display_render(void *fb)
{
    uint16_t *frameBuffer = (uint16_t *)fb;
    uint16_t *shadowBuffer16 = (uint16_t *)shadowBuffer;

    // Process each 16-bit pixel
    for (size_t i = 0; i < FB_SIZE / sizeof(uint16_t); i++) {
        // Extract the 16-bit RGB565 value
        // Store in shadow buffer with byte order swapped
        // This fixes endianness issues which can cause color problems
        shadowBuffer16[i] = __builtin_bswap16(frameBuffer[i]);
    }

    display_write(displayDev, 0, 0, &displayBufDesc, shadowBuffer);
}

/*
 * The keypad light is a plain GPIO: dimmed in software, a pulse every
 * KEYPAD_PERIOD_US (one timer lights it, another darkens it after the duty)
 */
#define KEYPAD_PERIOD_US 4000
static uint32_t keypadOnUs;

static void keypadOff(struct k_timer *t)
{
    (void)t;
    gpio_pin_set_dt(&led_keyboard, 0);
}
K_TIMER_DEFINE(keypadOffTimer, keypadOff, NULL);

static void keypadOn(struct k_timer *t)
{
    (void)t;
    gpio_pin_set_dt(&led_keyboard, 1);
    k_timer_start(&keypadOffTimer, K_USEC(keypadOnUs), K_NO_WAIT);
}
K_TIMER_DEFINE(keypadOnTimer, keypadOn, NULL);

/** Keypad light, 0 to 100 % of the time lit */
static void keypad_setLevel(uint32_t pct)
{
    k_timer_stop(&keypadOnTimer);
    k_timer_stop(&keypadOffTimer);
    if (pct == 0 || pct >= 100) {
        gpio_pin_set_dt(&led_keyboard, pct >= 100 ? 1 : 0);
        return;
    }
    keypadOnUs = KEYPAD_PERIOD_US * pct / 100;
    if (keypadOnUs < 100)
        keypadOnUs = 100;
    k_timer_start(&keypadOnTimer, K_NO_WAIT, K_USEC(KEYPAD_PERIOD_US));
}

void display_setBacklightLevel(uint8_t level)
{
    if (level > 100)
        level = 100;

    // Calculate duty cycle (1000us period = 1kHz) on pin A02
    uint32_t period_us = 1000; // 1kHz PWM frequency
    uint32_t adjusted_brightness_percent = 0;

    if (level > 0) {
        // Apply non-linear mapping for better low-end brightness control
        adjusted_brightness_percent = roundf(level * level / 105.0) + 5;
    }

    uint32_t pulse_us = (period_us * adjusted_brightness_percent) / 100;

    int ret = pwm_set_dt(&pwm_lcd_backlight, PWM_USEC(period_us),
                         PWM_USEC(pulse_us));

    if (ret < 0) {
        LOG_ERR("Failed to set display PWM: %d", ret);
    }

    // The keypad: as Settings > Display > Keypad light says
    keypad_setLevel(level == 0 ? 0 :
                    state.settings.keypadLight == 2 ? 0 :
                    state.settings.keypadLight == 1 ? 100 :
                    adjusted_brightness_percent);
}
