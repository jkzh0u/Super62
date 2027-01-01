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
    /* There once the option byte is set: see extra_ram_rt950.c */
    EXTRA (rwx) : ORIGIN = 0x20018000, LENGTH = 128K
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
         * The first 256 KB of the flash run at full speed, 128 KB with the
         * extra memory (extra_ram_rt950.c); the rest waits. First what runs
         * on every sample and draws the screen, then the speech decoders;
         * at the end of .text the words of the voice prompts.
         */
        *kernel.c.o(.text .text.* .rodata .rodata.*)
        /* 14400 times a second while DMR is sent */
        *(.text.fast)
        /* Speech encoding, in a DMR_TX build: too slow above this */
        *mbe_speech_analysis.c.o(.text .text.* .rodata .rodata.*)
        *ambe*enc*.c.o(.text .text.* .rodata .rodata.*)
        *mbe_encoder.c.o(.text .text.* .rodata .rodata.*)
        *mbe_tone_*.c.o(.text .text.* .rodata .rodata.*)
        *DmrTxVoice.c.o(.text .text.* .rodata .rodata.*)
        *pffft*.c.o(.text .text.* .rodata .rodata.*)
        *audio_rt950.c.o(.text .text.*)
        /* The call signs' filters: 8000 times a second */
        *Morse.c.o(.text.morse_feed .rodata.coeff)
        *Demod.c.o(.text .text.* .rodata .rodata.*)
        *DstarRx.c.o(.text .text.* .rodata .rodata.*)
        *P25P2.c.o(.text .text.* .rodata .rodata.*)
        *protocols/conv.c.o(.text .text.* .rodata .rodata.*)
        *graphics_scaled.c.o(.text .text.*)
        *display_rt950.c.o(.text .text.*)
        *TetraRestore.c.o(.text .text.* .rodata .rodata.*)
        *TetraBurst.c.o(.text .text.* .rodata .rodata.*)
        *libtetra/src/l1/*.o(.text .text.* .rodata .rodata.*)
        *libtetra/src/l2/*.o(.text .text.* .rodata .rodata.*)
        *libtetra/src/dmo_rx.c.o(.text .text.* .rodata .rodata.*)
        *OpMode_*.cpp.o(.text.*update* .text.*process*)
        *OpMode_TETRA.cpp.o(.text .text.* .rodata .rodata.*)
        *mbe_*.c.o(.text .text.*)
        *mbelib.c.o(.text .text.*)
        *pffft.c.o(.text.*radf* .text.*radb* .text.*pass* .text.*rfft* .text.*cfft* .text.*transform*)
        *libm.a:*(.text .text.* .rodata .rodata.*)
        *libgcc.a:*(.text .text.* .rodata .rodata.*)
        *libc*.a:*mem*(.text .text.*)
        *libtetra/src/*.o(.text .text.* .rodata .rodata.*)
        *openacelp/src/*.o(.text .text.* .rodata .rodata.*)
        *ambe*.c.o(.text .text.*)
        *imbe7200x4400.c.o(.text .text.*)
        *ecc*.c.o(.text .text.*)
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
    _image_end = LOADADDR(.data) + SIZEOF(.data);

    /* One digital mode at a time: their receivers in the same place. Not
     * cleared at the start: each sets its own up. The names are those of
     * CONFIG_MODE_SECTION and CONFIG_UI_SCRATCH_SECTION (hwconfig.h). */
    OVERLAY : {
        .mode_tetra { *(.bss.mode.tetra) }
        /* The samples are all the digital modes' but TETRA's; after them the
         * modes with receivers in the extra memory keep calls to replay */
        .mode_dmr { *(.bss.mode.samples) _mode_free = .; *(.bss.mode.dmr) }
        .mode_fm { *(.bss.mode.fm) }
    } > RAM
    _mode_end = .;
    OVERLAY : {
        .scratch_calls { *(.bss.scratch.calls) }
        .scratch_sound { *(.bss.scratch.sound) }
        .scratch_test { *(.bss.scratch.test) }
        .scratch_finder { *(.bss.scratch.finder) }
        .scratch_dmr { *(.bss.scratch.dmr1) *(.bss.scratch.dmr2) }
        .scratch_spectrum { *(.bss.scratch.spectrum) }
        .scratch_nxdn { *(.bss.scratch.nxdn) }
        .scratch_dpmr { *(.bss.scratch.dpmr) }
        .scratch_p25 { *(.bss.scratch.p25) }
        .scratch_fox { *(.bss.scratch.fox) }
        .scratch_places { *(.bss.scratch.places) }
        .scratch_sstvtx { *(.bss.scratch.sstvtx) }
    } > RAM

    /* What the other digital modes send with (the Makefile's DV_SEND): one
     * at a time, each set up as it is keyed. In the main RAM: the extra
     * memory is full */
    OVERLAY : {
        .send_p25 { *OpMode_P25.cpp.o(.bss._ZL*tx*) }
        .send_nxdn { *OpMode_NXDN.cpp.o(.bss._ZL*tx*) }
        .send_dv { *OpMode_DV.cpp.o(.bss._ZL*tx*) }
        .send_dpmr { *OpMode_DPMR.cpp.o(.bss._ZL*tx*) }
    } > RAM
    /* And what no longer fits the extra memory with them */
    .send_rest (NOLOAD) : { *DstarRx.c.o(.bss.order) } > RAM

    /* The extra memory. Its modes too run one at a time, each clearing its
     * own at the start; so do the two speech decoders with their tables. */
    OVERLAY ORIGIN(EXTRA) : {
        /* TETRA's direct mode; after it the calls kept */
        .extra_tetra { *OpMode_TETRA.cpp.o(.bss.extra) *TetraBurst.c.o(.bss .bss.*) . = ALIGN(8); _extra_tetra_end = .; }
        /* The samples of a DMR call being sent (make DMR_TX=1); the DMR
         * calls kept start after them */
        .extra_dmrtx { *OpMode_DMR.cpp.o(.bss.extra) *DmrTxVoice.c.o(.bss.extra.txstack) *(.bss.extra.txstack) . = ALIGN(8); _extra_dmrtx_end = .; }
        .extra_nxdn { *OpMode_NXDN.cpp.o(.bss.extra) *protocols/NXDN/*.o(.bss.extra) }
        .extra_p25 { *OpMode_P25.cpp.o(.bss.extra) }
        .extra_dv { *OpMode_DV.cpp.o(.bss.extra) *OpMode_DPMR.cpp.o(.bss.extra) }
        /* IMBE's table, for P25 and NXDN: after the longer of the two */
        .extra_imbe { . += 29K; *imbe7200x4400.c.o(.bss.extra) }
        /* M17 (make M17=1): Codec2's thread and the receiver; its state is
         * with the speech decoders below */
        .extra_m17 { *(.bss.extra.m17) }
        /* AMBE's tables, after all of these */
        .extra_ambe { . += 35456; _extra_ambe = .; *ambe3600x2450.c.o(.bss.extra) }
        .extra_dstar { . += 35456; *ambe3600x2400.c.o(.bss.extra) }
    } > EXTRA
    ASSERT(SIZEOF(.extra_nxdn) <= 24K && SIZEOF(.extra_p25) <= 24K,
           "IMBE's table over the receivers that use it")
    ASSERT(SIZEOF(.extra_dv) <= 35456 && SIZEOF(.extra_imbe) <= 35456,
           "A receiver over AMBE's tables")
    ASSERT(SIZEOF(.extra_dmrtx) <= 35456,
           "DMR's samples over AMBE's tables")
    /* The AMBE and IMBE modes' speech; the others have the player of the
     * calls kept at its end, and all before that to keep them in */
    OVERLAY : {
        /* Sending DMR: the speech encoder, the decoder stopped meanwhile */
        .extra_txenc { *DmrTxVoice.c.o(.bss.extra) *(.bss.extra.txenc) . = ALIGN(8); _extra_txenc_end = .; }
        .extra_speech { *DmrSpeech.c.o(.bss.extra) }
        .extra_m17pool { *(.bss.extra.m17pool) }
        .extra_player { . += 48K; _extra_player = .; *(.bss.extra.player) }
    } > EXTRA
    ASSERT(SIZEOF(.extra_txenc) <= SIZEOF(.extra_speech),
           "The speech encoder past the speech decoder")
    ASSERT(SIZEOF(.extra_m17pool) <= SIZEOF(.extra_speech),
           "Codec2 past the speech decoder")
    ASSERT(SIZEOF(.extra_player) <= SIZEOF(.extra_speech),
           "The player past the speech decoder")
    .extra (NOLOAD) : {
        . = ALIGN(4);
        _sextra = .;
        /* All else of the modes and decoders that need it, but what the UI
         * reads of them at any time (*Status.c) */
        *mbelib-neo/*.o(.bss .bss.*)
        *OpMode_NXDN.cpp.o(.bss .bss.*)
        *OpMode_P25.cpp.o(.bss .bss.*)
        *OpMode_DV.cpp.o(.bss .bss.*)
        *OpMode_DPMR.cpp.o(.bss .bss.*)
        *protocols/NXDN/*.o(EXCLUDE_FILE(*Status.c.o) .bss EXCLUDE_FILE(*Status.c.o) .bss.*)
        *protocols/P25/*.o(EXCLUDE_FILE(*Status.c.o) .bss EXCLUDE_FILE(*Status.c.o) .bss.*)
        *protocols/DV/*.o(EXCLUDE_FILE(*Status.c.o) .bss EXCLUDE_FILE(*Status.c.o) .bss.*)
        *protocols/DSTAR/*.o(.bss .bss.*)
        *protocols/YSF/*.o(.bss .bss.*)
        *protocols/DPMR/*.o(EXCLUDE_FILE(*Status.c.o) .bss EXCLUDE_FILE(*Status.c.o) .bss.*)
        *protocols/conv.c.o(.bss .bss.*)
        /* Sending DMR: small buffers, filled before each use */
        *(.bss.extra.txbuf)
        *(.bss.extra .psram_section)
        . = ALIGN(4);
        _eextra = .;
    } > EXTRA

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
