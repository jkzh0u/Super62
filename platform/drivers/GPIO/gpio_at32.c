/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include "drivers/GPIO/gpio_at32.h"
#include "at32f403a.h"

static struct gpioPort *portOf(const struct gpioDev *dev)
{
    return (struct gpioPort *)dev->priv;
}

static int gpioAt32_mode(const struct gpioDev *dev, const uint8_t pin,
                         const uint16_t mode)
{
    struct gpioPort *port = portOf(dev);
    uint32_t bits;

    switch (mode & 0xff) {
        case INPUT:
            bits = 0x4;
            break;
        case INPUT_PULL_UP:
            bits = 0x8;
            port->scr = 1u << pin;
            break;
        case INPUT_PULL_DOWN:
            bits = 0x8;
            port->clr = 1u << pin;
            break;
        case ANALOG:
            bits = 0x0;
            break;
        case OUTPUT:
            bits = 0x3;
            break;
        case OPEN_DRAIN:
            bits = 0x7;
            break;
        case ALTERNATE:
            bits = 0xb;
            break;
        case ALTERNATE_OD:
            bits = 0xf;
            break;
        default:
            return -EINVAL;
    }

    volatile uint32_t *cfg = (pin < 8) ? &port->cfglr : &port->cfghr;
    unsigned shift = (pin & 7u) * 4;
    uint32_t primask;
    __asm__ volatile("mrs %0, primask\n cpsid i" : "=r"(primask)::"memory");
    *cfg = (*cfg & ~(0xfu << shift)) | (bits << shift);
    __asm__ volatile("msr primask, %0" ::"r"(primask) : "memory");
    return 0;
}

static void gpioAt32_set(const struct gpioDev *dev, const uint8_t pin)
{
    portOf(dev)->scr = 1u << pin;
}

static void gpioAt32_clear(const struct gpioDev *dev, const uint8_t pin)
{
    portOf(dev)->clr = 1u << pin;
}

static bool gpioAt32_read(const struct gpioDev *dev, const uint8_t pin)
{
    return (portOf(dev)->idt & (1u << pin)) != 0;
}

static const struct gpioApi gpioAt32_ops = {
    .mode = gpioAt32_mode,
    .set = gpioAt32_set,
    .clear = gpioAt32_clear,
    .read = gpioAt32_read,
};

const struct gpioDev GpioA = { &gpioAt32_ops, GPIO_PORT(0) };
const struct gpioDev GpioB = { &gpioAt32_ops, GPIO_PORT(1) };
const struct gpioDev GpioC = { &gpioAt32_ops, GPIO_PORT(2) };
const struct gpioDev GpioD = { &gpioAt32_ops, GPIO_PORT(3) };
const struct gpioDev GpioE = { &gpioAt32_ops, GPIO_PORT(4) };
