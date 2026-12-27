/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * ST7789 of the Radtel RT-950 Pro, 240 x 320, on an 8 bit parallel bus: the
 * data on PD8 to PD15. The other pins of port D are keys: only the bus's own
 * bits are ever written.
 */

#include "interfaces/display.h"
#include "interfaces/delays.h"
#include "core/graphics_scaled.h"
#include "drivers/GPIO/gpio_at32.h"
#include "at32f403a.h"

#define PORT GPIO_PORT(3)
#define WR (1u << 0)
#define CS (1u << 1)
#define RST (1u << 2)
#define DC (1u << 3)

/* Turns of wait()'s loop, about 4 cycles each: about 100 and 170 ns */
#define SHORT_WAIT (CPU_HZ / 40000000u)
#define LONG_WAIT (CPU_HZ / 24000000u)

static inline void wait(uint32_t turns)
{
    while (turns-- > 0)
        __asm__ volatile("nop");
}

static inline void put(uint32_t byte)
{
    /* The byte, with WR low; the panel reads it as WR goes high */
    PORT->scr = (byte << 8) | ((~byte & 0xff) << 24) | (WR << 16);
    /* The panel's sheet allows 66 ns a byte, which has not been tried on
     * this board; this is about the pace Radtel's firmware writes at */
    wait(SHORT_WAIT);
    PORT->scr = WR;
    wait(LONG_WAIT);
}

static void command(uint8_t cmd, const uint8_t *args, size_t n)
{
    PORT->scr = (CS | DC) << 16;
    put(cmd);
    PORT->scr = DC;
    while (n-- > 0)
        put(*args++);
    PORT->scr = CS;
}

static void window(uint16_t y, uint16_t rows)
{
    const uint8_t cols[] = { 0, 0, (GFX_SCALED_WIDTH - 1) >> 8,
                             (GFX_SCALED_WIDTH - 1) & 0xff };
    uint16_t end = (uint16_t)(y + rows - 1);
    const uint8_t range[] = { (uint8_t)(y >> 8), (uint8_t)y,
                              (uint8_t)(end >> 8), (uint8_t)end };
    command(0x2A, cols, sizeof(cols));
    command(0x2B, range, sizeof(range));
}

void display_sendBand(uint16_t y, uint16_t rows, const uint16_t *pixels)
{
    window(y, rows);
    PORT->scr = (CS | DC) << 16;
    put(0x2C);
    PORT->scr = DC;
    for (size_t n = (size_t)rows * GFX_SCALED_WIDTH; n > 0; n--) {
        put(*pixels >> 8);
        put(*pixels++ & 0xff);
    }
    PORT->scr = CS;
}

void display_init()
{
    /* Dark until the first frame is there */
    gpioDev_setMode(&GpioC, 6, ALTERNATE);
    gpioDev_setMode(&GpioB, 3, ALTERNATE);
    TMR8->div = 119; /* 1 MHz */
    TMR8->pr = 999;
    TMR8->c1dt = 0;
    TMR8->cm1 = 6u << 4;
    TMR8->cctrl = 1u;
    TMR8->brk = 1u << 15;
    TMR8->swevt = 1;
    TMR8->ctrl1 = 1;
    TMR2->div = 119;
    TMR2->pr = 999;
    TMR2->c2dt = 0;
    TMR2->cm1 = 6u << 12;
    TMR2->cctrl = 1u << 4;
    TMR2->swevt = 1;
    TMR2->ctrl1 = 1;

    PORT->scr = WR | CS | RST | DC;
    for (uint8_t pin = 0; pin < 16; pin++) {
        if (pin < 4 || pin > 7)
            gpioDev_setMode(&GpioD, pin, OUTPUT);
    }

    PORT->scr = RST << 16;
    delayMs(10);
    PORT->scr = RST;
    delayMs(120);
    command(0x01, NULL, 0); /* Software reset */
    delayMs(150);
    command(0x11, NULL, 0); /* Out of sleep */
    delayMs(120);
    command(0x3A, (const uint8_t[]){ 0x55 }, 1); /* 16 bits a pixel */
    command(0x36, (const uint8_t[]){ 0xC0 }, 1); /* Which way is up */
    command(0x21, NULL, 0); /* Inverted, as this panel needs */
    command(0x13, NULL, 0);

    window(0, GFX_SCALED_HEIGHT);
    PORT->scr = (CS | DC) << 16;
    put(0x2C);
    PORT->scr = DC;
    for (size_t n = 2u * GFX_SCALED_WIDTH * GFX_SCALED_HEIGHT; n > 0; n--)
        put(0);
    PORT->scr = CS;
    command(0x29, NULL, 0); /* On */
    gfxScaled_invalidate();
}

void display_terminate()
{
    display_setBacklightLevel(0);
    command(0x28, NULL, 0);
}

/* graphics.c sends bands (display_sendBand()), not a framebuffer */
void display_renderRows(uint8_t startRow, uint8_t endRow, void *fb)
{
    (void)startRow;
    (void)endRow;
    (void)fb;
}

void display_render(void *fb)
{
    (void)fb;
}

void display_setContrast(uint8_t contrast)
{
    (void)contrast;
}

void display_setBacklightLevel(uint8_t level)
{
    if (level > 100)
        level = 100;
    TMR8->c1dt = level * 10u;
    /* The keys' light with the screen's, dimmer */
    TMR2->c2dt = level * 5u;
}
