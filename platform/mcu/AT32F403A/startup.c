/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdint.h>
#include <string.h>
#include "at32f403a.h"
#include "interfaces/platform.h"

extern uint32_t _isr_stack_end[], _sidata[], _sdata[], _edata[], _sbss[],
    _ebss[], _sextra[], _eextra[];
extern void (*__init_array_start[])(void), (*__init_array_end[])(void);

int main(void);
void PendSV_Handler(void);
void SysTick_Handler(void);
/* The board's: everything that sends, off. Touches no variable */
void platform_safeState(void);

/*
 * Something went wrong for good: start again. A loop here would leave the
 * radio on, and deaf, until the battery is out.
 */
static void Fault_Handler(void)
{
    platform_safeState();
    SCB_AIRCR = 0x05FA0004;
    for (;;)
        ;
}

/* Of the device interrupts only the serial ports' are enabled */
static void Unused_Handler(void)
{
}

__attribute__((weak)) void USART1_Handler(void)
{
}

__attribute__((weak)) void UART4_Handler(void)
{
}

__attribute__((noreturn, used)) static void start(void)
{
    /* What the bootloader left running, off */
    SYSTICK_CTRL = 0;
    for (int i = 0; i < 3; i++) {
        NVIC_ICER(i) = 0xFFFFFFFF;
        NVIC_ICPR(i) = 0xFFFFFFFF;
    }
    extern const uint32_t _vectors[];
    SCB_VTOR = (uint32_t)_vectors;
    SCB_CPACR |= 0xFu << 20; /* The FPU */
    __asm__ volatile("dsb\n isb");
    platform_safeState();

    memcpy(_sdata, _sidata, (size_t)((char *)_edata - (char *)_sdata));
    memset(_sbss, 0, (size_t)((char *)_ebss - (char *)_sbss));
    if (platform_extraRam())
        memset(_sextra, 0, (size_t)((char *)_eextra - (char *)_sextra));
    __asm__ volatile("cpsie i");
    for (void (**f)(void) = __init_array_start; f < __init_array_end; f++)
        (*f)();
    main();
    Fault_Handler();
    for (;;)
        ;
}

__attribute__((naked, noreturn)) void Reset_Handler(void)
{
    /* The bootloader jumps here with a stack of its own */
    __asm__ volatile("cpsid i               \n"
                     "ldr r0, =_isr_stack_end \n"
                     "msr msp, r0           \n"
                     "movs r0, #0           \n"
                     "msr control, r0       \n"
                     "isb                   \n"
                     "b start               \n"
                     ".ltorg                \n");
}

void TMR3_Handler(void) __attribute__((weak, alias("Unused_Handler")));

#define UNUSED4 Unused_Handler, Unused_Handler, Unused_Handler, Unused_Handler
#define UNUSED16 UNUSED4, UNUSED4, UNUSED4, UNUSED4

__attribute__((section(".vectors"), used)) void (*const vectors[])(void) = {
    (void (*)(void))_isr_stack_end,
    Reset_Handler,
    Unused_Handler, /* NMI */
    Fault_Handler,
    Fault_Handler,
    Fault_Handler,
    Fault_Handler,
    NULL,
    NULL,
    NULL,
    NULL,
    Unused_Handler, /* SVC */
    Unused_Handler,
    NULL,
    PendSV_Handler,
    SysTick_Handler,
    /* Interrupts 0 to 28 */
    UNUSED16, UNUSED4, UNUSED4, UNUSED4, Unused_Handler,
    TMR3_Handler, /* 29: the tones of a picture sent */
    Unused_Handler, Unused_Handler,
    UNUSED4,
    Unused_Handler,
    USART1_Handler, /* 37 */
    Unused_Handler,
    Unused_Handler,
    UNUSED4,
    UNUSED4,
    UNUSED4,
    UART4_Handler, /* 52 */
    Unused_Handler,
    Unused_Handler,
    Unused_Handler,
    UNUSED4,
    UNUSED4,
    UNUSED16,
};

/* ---- What newlib asks of a system ---- */

void *_sbrk(int incr)
{
    extern char _heap[], _heap_end[];
    static char *top = _heap;
    if (top + incr > _heap_end)
        return (void *)-1;
    char *p = top;
    top += incr;
    return p;
}

void _exit(int status)
{
    (void)status;
    Fault_Handler();
    for (;;)
        ;
}
