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
        /*
         * The first 256 KB of the flash run at full speed, the rest waits:
         * first what the receivers and the screen need, at the end of
         * .text the words of the voice prompts.
         */
        *kernel.c.o(.text .text.* .rodata .rodata.*)
        *audio_rt950.c.o(.text .text.*)
        *TetraDemod.c.o(.text .text.* .rodata .rodata.*)
        *TetraRestore.c.o(.text .text.* .rodata .rodata.*)
        *OpMode_TETRA.cpp.o(.text .text.* .rodata .rodata.*)
        *libtetra/src/*.o(.text .text.* .rodata .rodata.*)
        *openacelp/src/*.o(.text .text.* .rodata .rodata.*)
        *libm.a:*(.text .text.* .rodata .rodata.*)
        *libgcc.a:*(.text .text.* .rodata .rodata.*)
        *libc*.a:*mem*(.text .text.*)
        *graphics_scaled.c.o(.text .text.*)
        *display_rt950.c.o(.text .text.*)
        *(EXCLUDE_FILE(*voicePromptData.S.o) .text EXCLUDE_FILE(*voicePromptData.S.o) .text.*)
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

    /* One digital mode at a time: their receivers in the same place. Not
     * cleared at the start: each sets its own up. The names are those of
     * CONFIG_MODE_SECTION and CONFIG_UI_SCRATCH_SECTION (hwconfig.h). */
    OVERLAY : {
        .mode_tetra { *(.bss.mode.tetra) }
        .mode_dmr { *(.bss.mode.dmr) }
    } > RAM
    OVERLAY : {
        .scratch_calls { *(.bss.scratch.calls) }
        .scratch_test { *(.bss.scratch.test) }
        .scratch_finder { *(.bss.scratch.finder) }
        .scratch_dmr { *(.bss.scratch.dmr1) *(.bss.scratch.dmr2) }
    } > RAM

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
