/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Radtel RT-950 Pro: AT32F403A, the application's part of the flash. The
 * bootloader is below it. It looks for the radio's name at 0x3E0 and 0x7E0
 * of the image, so the code starts after them.
 */
ENTRY(Reset_Handler)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08003000, LENGTH = 0x080F0000 - 0x08003000
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 96K
}

SECTIONS
{
    .head : {
        _vectors = .;
        KEEP(*(.vectors))
        . = 0x3E0;
        KEEP(*(.tag1))
        . = 0x7E0;
        KEEP(*(.tag2))
        . = 0x800;
    } > FLASH

    .text : {
        *(.text .text.*)
        *(.rodata .rodata.*)
        . = ALIGN(4);
        __init_array_start = .;
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array))
        __init_array_end = .;
    } > FLASH

    .ARM.exidx : {
        __exidx_start = .;
        *(.ARM.exidx*)
        __exidx_end = .;
    } > FLASH

    /* The interrupts' stack at the very bottom: one too deep faults, in
     * place of writing over something */
    .isr_stack (NOLOAD) : {
        . = . + 1K;
        . = ALIGN(8);
        _isr_stack_end = .;
    } > RAM

    .main_stack (NOLOAD) : {
        _main_stack = .;
        . = . + 4K;
        _main_stack_end = .;
    } > RAM

    .data : {
        . = ALIGN(4);
        _sdata = .;
        *(.data .data.*)
        . = ALIGN(4);
        _edata = .;
    } > RAM AT > FLASH
    _sidata = LOADADDR(.data);

    .bss (NOLOAD) : {
        . = ALIGN(4);
        _sbss = .;
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(8);
        _ebss = .;
    } > RAM

    .heap (NOLOAD) : {
        _heap = .;
        . = . + 2K; /* At least; the rest of the RAM is its own too */
    } > RAM
    _heap_end = ORIGIN(RAM) + LENGTH(RAM);

    /DISCARD/ : { *(.ARM.attributes) *(.comment) *(.note*) }
}
