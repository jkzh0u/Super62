/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AT32F403A_H
#define AT32F403A_H

/*
 * The registers of the Artery AT32F403A that this port uses. Most of its
 * peripherals have the layout of the STM32F1's.
 */

#include <stdint.h>

#define REG32(addr) (*(volatile uint32_t *)(addr))

/* Clocks (CRM) */
#define CRM_CTRL REG32(0x40021000)
#define CRM_CFG REG32(0x40021004)
#define CRM_APB2EN REG32(0x40021018)
#define CRM_APB1EN REG32(0x4002101C)
#define CRM_AHBEN REG32(0x40021014)
#define CRM_MISC2 REG32(0x40021054)

/* Pin multiplexing (AFIO) */
#define IOMUX_REMAP REG32(0x40010004)

/* GPIO ports */
struct gpioPort {
    volatile uint32_t cfglr;
    volatile uint32_t cfghr;
    volatile uint32_t idt;
    volatile uint32_t odt;
    volatile uint32_t scr; /* Set, and clear in the high half */
    volatile uint32_t clr;
    volatile uint32_t wpr;
};
#define GPIO_PORT(n) ((struct gpioPort *)(0x40010800 + 0x400 * (n)))

/* SPI2 */
#define SPI2_CTRL1 REG32(0x40003800)
#define SPI2_CTRL2 REG32(0x40003804)
#define SPI2_STS REG32(0x40003808)
#define SPI2_DT REG32(0x4000380C)

/* Serial ports */
struct usart {
    volatile uint32_t sts;
    volatile uint32_t dt;
    volatile uint32_t baudr;
    volatile uint32_t ctrl1;
};
#define USART1 ((struct usart *)0x40013800)
#define UART4 ((struct usart *)0x40004C00)

/* ADC1 */
#define UART4_STS REG32(0x40004C00)
#define UART4_DT REG32(0x40004C04)
#define UART4_BAUDR REG32(0x40004C08)
#define UART4_CTRL1 REG32(0x40004C0C)
#define USART3_STS REG32(0x40004800)
#define USART3_DT REG32(0x40004804)
#define USART3_BAUDR REG32(0x40004808)
#define USART3_CTRL1 REG32(0x4000480C)

#define ADC1_STS REG32(0x40012400)
#define ADC1_CTRL2 REG32(0x40012408)
#define ADC1_SPT2 REG32(0x40012410)
#define ADC1_OSQ1 REG32(0x4001242C)
#define ADC1_OSQ3 REG32(0x40012434)
#define ADC1_ODT REG32(0x4001244C)
#define ADC1_PSQ REG32(0x40012438)  /* The preempted group's channels */
#define ADC1_PDT1 REG32(0x4001243C) /* ... and its first result */

#define ADC2_STS REG32(0x40012800)
#define ADC2_CTRL2 REG32(0x40012808)
#define ADC2_SPT2 REG32(0x40012810)
#define ADC2_OSQ3 REG32(0x40012834)
#define ADC2_ODT REG32(0x4001284C)

/* DMA1: its flags and channel 1 */
#define DMA1_STS REG32(0x40020000)
#define DMA1_CLR REG32(0x40020004)
#define DMA1_C1CTRL REG32(0x40020008)
#define DMA1_C1DTCNT REG32(0x4002000C)
#define DMA1_C1PADDR REG32(0x40020010)
#define DMA1_C1MADDR REG32(0x40020014)

/* DAC, channel 1 */
#define DAC_CTRL REG32(0x40007400)
#define DAC_D1DTH12R REG32(0x40007408)
/* Channel 2, 8 bits: the transmit amplifier's drive */
#define DAC_D2DTH8R REG32(0x4000741C)

/* DMA2: its flags and channel 3 */
#define DMA2_STS REG32(0x40020400)
#define DMA2_CLR REG32(0x40020404)
#define DMA2_C3CTRL REG32(0x40020430)
#define DMA2_C3DTCNT REG32(0x40020434)
#define DMA2_C3PADDR REG32(0x40020438)
#define DMA2_C3MADDR REG32(0x4002043C)

/* Timers */
struct timer {
    volatile uint32_t ctrl1;
    volatile uint32_t ctrl2;
    volatile uint32_t stctrl;
    volatile uint32_t iden;
    volatile uint32_t ists;
    volatile uint32_t swevt;
    volatile uint32_t cm1;
    volatile uint32_t cm2;
    volatile uint32_t cctrl;
    volatile uint32_t cval;
    volatile uint32_t div;
    volatile uint32_t pr;
    volatile uint32_t rpr;
    volatile uint32_t c1dt;
    volatile uint32_t c2dt;
    volatile uint32_t c3dt;
    volatile uint32_t c4dt;
    volatile uint32_t brk;
};
#define TMR2 ((struct timer *)0x40000000)
#define TMR3 ((struct timer *)0x40000400)
#define TMR4 ((struct timer *)0x40000800)
#define TMR6 ((struct timer *)0x40001000)
#define TMR8 ((struct timer *)0x40013400)

/* Watchdog, which the bootloader may have started */
#define WDT_CMD REG32(0x40003000)
#define WDT_RELOAD 0xAAAA

/* Cortex-M4 */
#define SYSTICK_CTRL REG32(0xE000E010)
#define SYSTICK_LOAD REG32(0xE000E014)
#define SYSTICK_VAL REG32(0xE000E018)
#define SCB_ICSR REG32(0xE000ED04)
#define SCB_VTOR REG32(0xE000ED08)
#define SCB_AIRCR REG32(0xE000ED0C)
#define SCB_SHPR3 REG32(0xE000ED20)
#define SCB_CPACR REG32(0xE000ED88)
#define NVIC_ISER(n) REG32(0xE000E100 + 4 * (n))
#define NVIC_ICER(n) REG32(0xE000E180 + 4 * (n))
#define NVIC_ICPR(n) REG32(0xE000E280 + 4 * (n))

/*
 * 240 MHz, the most this chip does: the digital modes' receivers take up to
 * two thirds of it. The peripheral buses run at 60 MHz, and the timers at
 * twice that.
 */
#define CPU_HZ 240000000u
#define TIMER_HZ 120000000u

#endif /* AT32F403A_H */
