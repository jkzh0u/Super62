# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Super950: this firmware for the Radtel RT-950 Pro. See README.md.
#
#   make -C platform/targets/rt950 -j
#
# Needs arm-none-eabi-gcc with newlib and python3. The TETRA libraries are
# fetched from GitHub the first time (scripts/rt950/fetch_tetra.sh); TETRA=0
# builds without them.

ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../../..)
OUT ?= $(ROOT)/build_rt950
CROSS ?= arm-none-eabi-
VERSION ?= $(shell git -C $(ROOT) describe --always --dirty 2>/dev/null || echo unknown)

TETRA ?= 1
# Spoken menus, 210 KB of flash: left out unless asked for
VOICE ?= 0
# 1: TETRA sets the receiver chip as before (radio_rt950.cpp)
TETRA_OLD_RX ?= 0
# The set of tries 3 on the TETRA test screen goes through: A, B or C
TETRA_SET ?= A
# DMR sending, a test build: not for the builds handed out. Needs the radio's
# extra memory turned on.
DMR_TX ?= 0
# 1: M17, a test build (receive only). Needs the radio's extra memory turned
# on. Codec2 is fetched from GitHub the first time (scripts/rt950/fetch_codec2.sh)
M17 ?= 0
DMR_RX_LOW ?= 0
# How it modulates, with live speech from the microphone: rosa, from the DAC,
# its signal taken out of the microphone's, as Rosa does (dmr_rosa_mic.c);
# reg, through the chip's registers. dac: from the DAC, silence only
DMR_TX_PATH ?= rosa
# 1: the speaker's audio taken out of what is received (leak_cancel.h). Off:
# in simulation it damaged the decoded speech with no leak there at all
LEAK_CANCEL ?= 0

SRC := $(addprefix openrtx/src/core/, \
    audio_path.cpp audio_stream.c battery.c bcast.c chlist.c cps.c crc.c datetime.c dtmf.c \
    fast_copy.c fm_data.c vsc.c gps.c satpass.c sgp4.c graphics.c graphics_scaled.c heard.c input.c mic_agc.c nvmem_access.c scan_look.c \
    openrtx.c pictures.c replay_compact.c roger_beep.c scan_skip.c spectrum.c \
    startup_sound.c sstv_tx.c state.c threads.c tone_scan.c utils.c voicePrompts.c \
    voicePromptUtils.c voicePromptData.S) \
  $(addprefix openrtx/src/rtx/, rtx.cpp OpMode_FM.cpp) \
  $(addprefix openrtx/src/ui/default/, \
    ui.c ui_fox.c ui_main.c ui_menu.c ui_modes.c ui_places.c ui_small.c ui_strings.c \
    ui_tall.c) \
  lib/QRCode/qrcode.c lib/minmea/minmea.c \
  $(addprefix platform/drivers/, \
    CPS/cps_io_builtin.c GPIO/gpio_at32.c NVM/eeep.c NVM/nvmem_rt950.c \
    baseband/BK4819.c baseband/SI4732.c baseband/radio_rt950.cpp baseband/tx_cal_rt950.c display/display_rt950.c \
    keyboard/keyboard_rt950.c) \
  $(addprefix platform/mcu/AT32F403A/, kernel.c startup.c) \
  $(addprefix platform/targets/rt950/, \
    main.c platform.c audio_rt950.c extra_ram_rt950.c gps_rt950.c rt950_flash.c \
    tetrarec_rt950.c selftest_rt950.c stubs.c)

SRC += openrtx/src/rtx/OpMode_DMR.cpp \
  $(addprefix openrtx/src/protocols/DMR/, \
    DmrAlias.c DmrCrypt.c DmrDemod.c DmrFec.c DmrLink.c DmrSpeech.c \
    DmrStatus.c DmrTrunk.c DmrVoice.c) \
  $(addprefix openrtx/src/core/, aes.c keyring.c)
ifeq ($(DMR_TX),1)
SRC += openrtx/src/protocols/DMR/DmrMod.c openrtx/src/protocols/DMR/DmrTx.c
ifeq ($(DMR_TX_PATH),dac)
SRC += platform/targets/rt950/dmr_txvoice_rt950.c
else
ifeq ($(DMR_TX_PATH),rosa)
SRC += platform/targets/rt950/dmr_rosa_mic.c
endif
MBE_ENC := $(addprefix lib/mbelib-neo/src/, core/mbe_encoder.c \
    core/mbe_speech_analysis.c core/mbe_tone_detect.c core/mbe_tone_fit.c \
    ambe/ambe_encoder.c ambe/ambe_enc_search.c ambe/ambe3600x2450_enc.c \
    ambe/ambe3600x2400_enc.c)
SRC += openrtx/src/protocols/DMR/DmrTxVoice.c \
    platform/targets/rt950/dmr_txenc_rt950.c $(MBE_ENC)
endif
endif

# Sending P25, NXDN, System Fusion, D-STAR and dPMR, Rosa's way as DMR: without
# TETRA, whose RAM DMR's sample buffer then takes, out of the extra memory: the
# speech encoder's stack there is larger, for IMBE's
DV_SEND := $(filter 1-rosa-0,$(DMR_TX)-$(DMR_TX_PATH)-$(TETRA))
ifneq ($(DV_SEND),)
SRC += openrtx/src/protocols/P25/P25Mod.c openrtx/src/protocols/P25/P25Crypt.c \
    openrtx/src/protocols/P25/P25Tx.c openrtx/src/protocols/NXDN/NxdnTx.c \
    openrtx/src/protocols/DV/DvTx.c openrtx/src/protocols/DPMR/DpmrTx.c
MBE_ENC += lib/mbelib-neo/src/imbe/imbe7200x4400_enc.c
SRC += lib/mbelib-neo/src/imbe/imbe7200x4400_enc.c
DV_SEND_DEFS := -DCONFIG_P25_TX -DCONFIG_NXDN_TX -DCONFIG_DV_TX \
    -DCONFIG_DPMR_TX -DC62_P25_TX_TG=1 -DC62_P25_TX_SRC=1 \
    -UTHREAD_STACK_TXVOICE -DTHREAD_STACK_TXVOICE=24576
endif

ifeq ($(M17),1)
C2_DIR := $(OUT)/codec2
SRC += openrtx/src/rtx/OpMode_M17.cpp \
  $(addprefix openrtx/src/protocols/M17/, \
    Callsign.cpp DSP.cpp Demodulator.cpp FrameDecoder.cpp FrameEncoder.cpp \
    Golay.cpp LinkSetupFrame.cpp MetaText.cpp Modulator.cpp) \
  $(addprefix openrtx/src/core/, audio_codec.c codec2_pool.c dsp.cpp)
C2_SRC := $(addprefix src/, codebook.c codebookd.c codebooknewamp1.c \
    codebooknewamp1_energy.c codec2.c codec2_fft.c dump.c interp.c kiss_fft.c \
    kiss_fftr.c lpc.c lsp.c newamp1.c nlp.c pack.c phase.c postfilter.c \
    quantise.c sine.c)
M17_DEFS := -DCONFIG_M17 -DCODEC2_MODE_EN_DEFAULT=0 \
    -DCODEC2_MODE_3200_EN=1 -DFREEDV_MODE_EN_DEFAULT=0
# It sends only with DMR's sending, Rosa's way (DMR_TX=1): the same
# microphone and the same way to the transmitter
ifeq ($(filter 1-rosa,$(DMR_TX)-$(DMR_TX_PATH)),)
M17_DEFS += -DCONFIG_M17_RX_ONLY
endif
M17_INCS := -isystem $(C2_DIR) -isystem $(C2_DIR)/src
endif

# The modes that need the extra memory (extra_ram_rt950.c), and speech.
# NXDN and P25 look for sites with TETRA's TetraRoam.c.
SRC += $(addprefix openrtx/src/rtx/, \
    OpMode_NXDN.cpp OpMode_P25.cpp OpMode_DV.cpp OpMode_DPMR.cpp) \
  $(addprefix openrtx/src/protocols/, \
    NXDN/NxdnCoding.c NXDN/NxdnCrypt.c NXDN/NxdnDemod.c NXDN/NxdnLink.c \
    NXDN/NxdnStatus.c NXDN/NxdnTrunk.c \
    P25/P25Coding.c P25/P25Demod.c P25/P25Link.c P25/P25P2.c P25/P25Status.c \
    P25/P25Trunk.c conv.c DSTAR/DstarRx.c YSF/YsfDemod.c YSF/YsfLink.c \
    DV/DvStatus.c DPMR/DpmrCoding.c DPMR/DpmrLink.c DPMR/DpmrStatus.c \
    DPMR/DpmrVoice.c TETRA/TetraRoam.c)

# Weather alerts, APRS, pagers and pictures
SRC += $(addprefix openrtx/src/protocols/AFSK/, Afsk.c Aprs.c Same.c) \
    openrtx/src/protocols/POCSAG/Pocsag.c openrtx/src/protocols/SSTV/Sstv.c \
    openrtx/src/protocols/ACARS/Acars.c openrtx/src/protocols/ACARS/AcarsList.c \
    openrtx/src/protocols/Morse/Morse.c

# mbelib-neo's decoders, as the C62's CMakeLists.txt builds them: PFFFT and
# the allocator in the precision they are written in, the rest in single
MBE := lib/mbelib-neo
MBE_FLOAT := $(addprefix $(MBE)/src/, core/mbelib.c core/mbe_voiced.c \
    core/mbe_pcm_convert.c core/mbe_adaptive.c core/mbe_subframe.c \
    core/mbe_unvoiced_fft.c core/mbe_cpu.c ambe/ambe3600x2450.c \
    ambe/ambe3600x2400.c ambe/ambe_common.c ecc/ecc.c ecc/ecc_const.c \
    ecc/ecc_soft.c ecc/ecc_soft_search.c imbe/imbe7200x4400.c)
MBE_DOUBLE := $(addprefix $(MBE)/, pffft/src/pffft.c \
    pffft/src/pffft_common.c openrtx_alloc.c)
SRC += $(MBE_FLOAT) $(MBE_DOUBLE)
MBE_FLAGS := -O2 -w -include $(ROOT)/$(MBE)/openrtx_alloc.h \
    -ffp-contract=fast -fno-math-errno -DMBE_OPENRTX -DMBE_STATIC \
    -DMBE_OPENRTX_SECTION='".bss.extra"' -DMBE_OPENRTX_POOL=10240 \
    -DMBE_OPENRTX_IMBE_SECTION='".bss.extra"' \
    -DPFFFT_STATIC_DEFINE -DPFFFT_SIMD_DISABLE=1 \
    $(addprefix -I$(ROOT)/$(MBE)/, include src/internal pffft/include \
    pffft/include/pffft pffft/src)

ifeq ($(TETRA),1)
TETRA_DIR := $(OUT)/tetra
SRC += openrtx/src/rtx/OpMode_TETRA.cpp \
  $(addprefix openrtx/src/protocols/TETRA/, \
    TetraActivity.c TetraBurst.c TetraCalls.c TetraConfig.c TetraDemod.c TetraFilter.c \
    TetraFocus.c TetraFollow.c TetraHunt.c TetraIds.c TetraRestore.c \
    TetraSpeech.c TetraStatus.c)
# Without the files for direct mode, the uplink and decryption
TETRA_LIB := $(addprefix libtetra/src/, \
    common.c dmo_rx.c tmo_rx.c l1/burst.c l1/l1.c l2/coding.c l2/conv.c l2/dmo_mac.c l2/lmac.c \
    l2/speech.c l2/tmo_mac.c l3/dmo_cc.c l3/lip.c l3/sds.c l3/tmo_l3.c l3/tmo_mle.c \
    util/bits.c) \
  $(addprefix openacelp/src/, oa_bits.c oa_dec.c oa_dsp.c oa_tables_tetra.c)
# Here, not in hwconfig.h: the demodulator is built without that
TETRA_DEFS := -DCONFIG_TETRA -DTETRA_DEMOD_CTX_SIZE=64
# The voice prompts, played by the thread that plays TETRA's speech, and
# Speex's narrowband decoder for them
ifeq ($(VOICE),1)
TETRA_DEFS += -DCONFIG_VP_SPEEX
SPEEX := lib/speex
SPEEX_SRC := $(addprefix $(SPEEX)/, bits.c cb_search.c exc_5_256_table.c \
    exc_5_64_table.c exc_8_128_table.c exc_10_16_table.c exc_10_32_table.c \
    exc_20_32_table.c filters.c gain_table.c gain_table_lbr.c lpc.c lsp.c \
    lsp_tables_nb.c ltp.c modes.c nb_celp.c quant_lsp.c speex.c \
    speex_callbacks.c vq.c window.c)
SRC += $(SPEEX_SRC)
endif
TETRA_INCS := -isystem $(ROOT)/$(SPEEX) -isystem $(TETRA_DIR)/config -isystem $(TETRA_DIR)/libtetra/include \
    -isystem $(TETRA_DIR)/openacelp/include
endif

CPU := -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
# Short lists, for the RAM: 4 keys, 4 frequencies found, 14 channels looked at in one go, 8 signals passed over, 16 tried first, 16 trunked channels. newlib's own thread types give way to those of our pthread.h
DMR_SYNTH_DEFS := -DCONFIG_DMR_TX_SYNTH -DCONFIG_DMR_TX_VOICE \
    -DCONFIG_DMR_TX_ENCODER_REMADE -DTHREAD_STACK_TXVOICE=19456 \
    -DCONFIG_DMR_TXSTACK_SECTION='".bss.extra.txstack"'
DMR_ROSA_DEFS := -DCONFIG_DMR_TX_ROSA -DCONFIG_DMR_TX_VOICE \
    -DCONFIG_DMR_TX_ENCODER_REMADE -DTHREAD_STACK_TXVOICE=19456 \
    -DCONFIG_DMR_TXSTACK_SECTION='".bss.extra.txstack"'
DEFS := -D_SYS__PTHREADTYPES_H_ -DPLATFORM_RT950 -DFONT_UBUNTU_REGULAR -DCONFIG_CHLIST -DKEYRING_MAX_ENTRIES=4 -DSCAN_FOUND_MAX=4 -DSCAN_LOOK_MAX=14 -DSCAN_SWEEP_SKIPS=8 -DFCSWEEP_LIST_MAX=16 -DDMR_TRUNK_LISTED=16 -DDMR_TRUNK_LEARNT=16 -DMBE_STATIC -DGIT_VERSION='"$(VERSION)"' $(TETRA_DEFS) $(if $(filter 1,$(VOICE)),,-DCONFIG_NO_VOICE) $(if $(filter 1,$(TETRA_OLD_RX)),-DTETRA_OLD_RX) $(if $(filter B C D,$(TETRA_SET)),-DTETRA_SET_$(TETRA_SET)) -DTETRA_SET_NAME='"$(TETRA_SET)"' $(if $(filter 1,$(DMR_TX)),-DCONFIG_DMR_TX -DCONFIG_DMR_TXBUF_SECTION='".bss.extra.txbuf"' $(if $(filter reg,$(DMR_TX_PATH)),$(DMR_SYNTH_DEFS)) $(if $(filter rosa,$(DMR_TX_PATH)),$(DMR_ROSA_DEFS))) $(if $(filter 1,$(LEAK_CANCEL)),-DCONFIG_LEAK_CANCEL) $(if $(filter 1,$(DMR_RX_LOW)),-DCONFIG_DMR_RX_LOW) $(M17_DEFS) $(DV_SEND_DEFS)
INCS := $(addprefix -I$(ROOT)/, platform/targets/rt950 platform/mcu/AT32F403A \
    openrtx/include platform lib/mbelib-neo/include lib/QRCode/include lib/minmea/include) $(TETRA_INCS) $(M17_INCS)
FLAGS := $(CPU) -Os -g -ffunction-sections -fdata-sections -fno-common \
    -Wall -Wno-format-truncation $(DEFS) $(INCS) -MMD -MP
CFLAGS := $(FLAGS) -std=gnu17
CXXFLAGS := $(FLAGS) -std=gnu++17 -fno-exceptions -fno-rtti -fno-threadsafe-statics \
    -fno-use-cxa-atexit
# (newlib-nano: its printf has no %lld and no %f)
LDFLAGS := $(CPU) -T$(ROOT)/platform/targets/rt950/rt950.ld -nostartfiles \
    --specs=nano.specs --specs=nosys.specs -Wl,--gc-sections \
    -Wl,-Map=$(OUT)/super950.map -Wl,--no-warn-rwx-segments \
    -Wl,--wrap=strstr,--wrap=sin,--wrap=cos
# The speech encoder's FFT plans in its own memory (dmr_txenc_rt950.c)
ifneq ($(filter 1-reg 1-rosa,$(DMR_TX)-$(DMR_TX_PATH)),)
LDFLAGS += -Wl,--wrap=mbe_openrtx_malloc
endif

OBJ := $(addprefix $(OUT)/, $(addsuffix .o, $(SRC))) \
    $(addprefix $(TETRA_DIR)/, $(addsuffix .o, $(TETRA_LIB))) \
    $(addprefix $(C2_DIR)/, $(addsuffix .o, $(C2_SRC)))

all: $(OUT)/super950.BTF

$(addprefix $(OUT)/, $(addsuffix .o, $(MBE_FLOAT) $(MBE_DOUBLE))): \
    CFLAGS := $(CFLAGS) $(MBE_FLAGS)
$(addprefix $(OUT)/, $(addsuffix .o, $(MBE_FLOAT))): \
    CFLAGS += -include $(ROOT)/$(MBE)/openrtx_float.h -fsingle-precision-constant

$(addprefix $(OUT)/, $(addsuffix .o, $(MBE_ENC))): \
    CFLAGS += $(MBE_FLAGS) -include $(ROOT)/$(MBE)/openrtx_float.h \
    -fsingle-precision-constant -DRT950_ENCODER_SOURCE \
    -include $(ROOT)/platform/targets/rt950/rt950_encalloc.h

$(addprefix $(OUT)/, $(addsuffix .o, $(SPEEX_SRC))): \
    CFLAGS := $(CFLAGS) -O2 -w -DHAVE_CONFIG_H

ifeq ($(TETRA),1)
$(TETRA_DIR)/fetched: $(ROOT)/scripts/rt950/fetch_tetra.sh
	sh $< $(TETRA_DIR)

$(OBJ): | $(TETRA_DIR)/fetched

$(TETRA_DIR)/%.c.o: $(OUT)/flags $(TETRA_DIR)/fetched
	$(CROSS)gcc $(CFLAGS) -w -I$(TETRA_DIR)/libtetra/src -c $(TETRA_DIR)/$*.c -o $@
endif

ifeq ($(M17),1)
$(C2_DIR)/fetched: $(ROOT)/scripts/rt950/fetch_codec2.sh
	sh $< $(C2_DIR)

$(OBJ): | $(C2_DIR)/fetched

# Codec2's allocations from its own pool, and for speed: a frame is due every
# 40 ms
$(C2_DIR)/%.c.o: $(OUT)/flags $(C2_DIR)/fetched
	$(CROSS)gcc $(CFLAGS) -O2 -w -fsingle-precision-constant \
	    -include $(ROOT)/openrtx/include/core/codec2_pool_alloc.h \
	    -c $(C2_DIR)/$*.c -o $@
endif

# What runs on every sample of TETRA: for speed, not size
SPEED := $(addprefix $(OUT)/openrtx/src/protocols/TETRA/, \
    TetraBurst.c.o TetraDemod.c.o TetraRestore.c.o)
$(SPEED): CFLAGS += -O2 -funroll-loops

# The satellites' arithmetic: smaller and faster with the FPU's own roots and
# fused multiplies
$(addprefix $(OUT)/openrtx/src/, core/sgp4.c.o core/satpass.c.o \
    ui/default/ui_places.c.o): CFLAGS += -fno-math-errno -ffp-contract=fast \
    -fno-inline-functions-called-once

$(OUT)/%.c.o: $(ROOT)/%.c $(OUT)/flags
	@mkdir -p $(@D)
	$(CROSS)gcc $(CFLAGS) -c $< -o $@

$(OUT)/%.cpp.o: $(ROOT)/%.cpp $(OUT)/flags
	@mkdir -p $(@D)
	$(CROSS)g++ $(CXXFLAGS) -c $< -o $@

$(OUT)/%.S.o: $(ROOT)/%.S $(OUT)/flags
	@mkdir -p $(@D)
	$(CROSS)gcc $(FLAGS) -c $< -o $@

ifeq ($(VOICE),1)
$(OUT)/openrtx/src/core/voicePromptData.S.o: $(ROOT)/voiceprompts_speex.vpc
endif

# Everything again when the version or an option changes
$(OUT)/flags: FORCE
	@mkdir -p $(@D)
	@echo '$(subst ',,$(CFLAGS))' | cmp -s - $@ || echo '$(subst ',,$(CFLAGS))' > $@

$(OUT)/super950.elf: $(OBJ) $(ROOT)/platform/targets/rt950/rt950.ld
	$(CROSS)g++ $(LDFLAGS) $(OBJ) -lm -o $@
	$(CROSS)size $@

$(OUT)/super950.bin: $(OUT)/super950.elf
	$(CROSS)objcopy -O binary $< $@

$(OUT)/super950.BTF: $(OUT)/super950.bin $(ROOT)/scripts/rt950/mkbtf.py
	python3 $(ROOT)/scripts/rt950/mkbtf.py $< $@

clean:
	rm -rf $(OUT)

FORCE:
.PHONY: all clean FORCE

-include $(OBJ:.o=.d)
