/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The GPS module on USART3, 9600 baud NMEA. This kernel has no device
 * interrupts: what arrives is taken every millisecond, just more often than
 * a character lasts.
 */

#include <stdbool.h>
#include <string.h>
#include "core/gps.h"
#include "interfaces/platform.h"
#include "at32f403a.h"
#include "hwconfig.h"

#define RDBF (1u << 5) /* Of USART3_STS: a character is there */
#define APB1_HZ 60000000u

static const struct gpioPin power = { &GpioA, 8 }; /* Low: on */

static char ring[128];
static volatile uint8_t head; /* Written by the tick */
static uint8_t tail;
static char line[84]; /* The sentence arriving; NMEA's longest is 82 */
static uint8_t length;
static volatile uint32_t heard;

void rt950_gpsTick(void)
{
    if (!(USART3_CTRL1 & 1u << 13) || !(USART3_STS & RDBF))
        return;
    ring[head] = (char)USART3_DT;
    head = (uint8_t)((head + 1) % sizeof(ring));
    heard++;
}

uint32_t rt950_gpsHeard(void)
{
    return heard;
}

static void enable(void *priv)
{
    (void)priv;
    CRM_APB1EN |= 1u << 18;
    gpioDev_set(&GpioB, 10);
    gpioDev_setMode(&GpioB, 10, ALTERNATE);
    gpioDev_setMode(&GpioB, 11, INPUT_PULL_UP);
    USART3_BAUDR = APB1_HZ / 9600;
    tail = head;
    length = 0;
    /* On, to receive and send */
    USART3_CTRL1 = (1u << 13) | (1u << 3) | (1u << 2);
    gpioPin_clear(&power);
}

static void disable(void *priv)
{
    (void)priv;
    gpioPin_set(&power);
    USART3_CTRL1 = 0;
    /* Not feeding the module through its input */
    gpioDev_setMode(&GpioB, 10, INPUT_PULL_DOWN);
}

static int getSentence(void *priv, char *buf, const size_t size)
{
    (void)priv;
    while (tail != head) {
        const char c = ring[tail];
        tail = (uint8_t)((tail + 1) % sizeof(ring));
        if (c == '$')
            length = 0;
        if (c != '\r' && c != '\n') {
            if (length < sizeof(line) - 1)
                line[length++] = c;
            continue;
        }
        if (length == 0)
            continue;
        const uint8_t n = length;
        length = 0;
        if (n >= size)
            return -1;
        memcpy(buf, line, n);
        buf[n] = '\0';
        return n;
    }
    return 0;
}

const struct gpsDevice *platform_initGps()
{
    static const struct gpsDevice gps = { NULL, enable, disable, getSentence };
    return &gps;
}
