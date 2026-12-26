/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GPIO_AT32_H
#define GPIO_AT32_H

#include "peripherals/gpio.h"

#ifdef __cplusplus
extern "C" {
#endif

/** The AT32F403A's ports, for struct gpioPin */
extern const struct gpioDev GpioA, GpioB, GpioC, GpioD, GpioE;

#ifdef __cplusplus
}
#endif

#endif /* GPIO_AT32_H */
