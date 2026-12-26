# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Super950: this firmware for the Radtel RT-950 Pro. See README.md.
#
#   make -C platform/targets/rt950 -j
#
# Needs arm-none-eabi-gcc with newlib and python3. TETRA's libraries and
# Codec2 are fetched from GitHub the first time (scripts/rt950/fetch_*.sh);
# TETRA=0 builds without TETRA's.

ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../../..)
OUT ?= $(ROOT)/build_rt950
CROSS ?= arm-none-eabi-
VERSION ?= $(shell git -C $(ROOT) describe --always --dirty 2>/dev/null || echo unknown)

TETRA ?= 1

SRC := $(addprefix openrtx/src/core/, \
    audio_codec.c audio_path.cpp audio_stream.c battery.c bcast.c chlist.c codec2_pool.c cps.c crc.c datetime.c dsp.cpp \
    fast_copy.c fm_data.c gps.c graphics.c graphics_scaled.c heard.c input.c mic_agc.c nvmem_access.c \
    openrtx.c replay_compact.c roger_beep.c scan_skip.c spectrum.c \
    state.c threads.c tone_scan.c utils.c voicePrompts.c \
    voicePromptUtils.c voicePromptData.S) \
  $(addprefix openrtx/src/rtx/, rtx.cpp OpMode_FM.cpp) \
  $(addprefix openrtx/src/ui/default/, \
    ui.c ui_main.c ui_menu.c ui_modes.c ui_small.c ui_strings.c ui_tall.c) \
  lib/QRCode/qrcode.c lib/minmea/minmea.c \
  $(addprefix platform/drivers/, \
    CPS/cps_io_builtin.c GPIO/gpio_at32.c NVM/eeep.c NVM/nvmem_rt950.c \
    baseband/BK4819.c baseband/SI4732.c baseband/radio_rt950.cpp display/display_rt950.c \
    keyboard/keyboard_rt950.c) \
  $(addprefix platform/mcu/AT32F403A/, kernel.c startup.c) \
  $(addprefix platform/targets/rt950/, \
    main.c platform.c audio_rt950.c extra_ram_rt950.c gps_rt950.c rt950_flash.c \
    selftest_rt950.c stubs.c)

SRC += openrtx/src/rtx/OpMode_DMR.cpp \
  $(addprefix openrtx/src/protocols/DMR/, \
    DmrAlias.c DmrCrypt.c DmrDemod.c DmrFec.c DmrLink.c DmrSpeech.c \
    DmrStatus.c DmrTrunk.c DmrVoice.c) \
  $(addprefix openrtx/src/core/, aes.c keyring.c)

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

# Weather alerts and APRS
SRC += $(addprefix openrtx/src/protocols/AFSK/, Afsk.c Aprs.c Same.c)

# M17
SRC += openrtx/src/rtx/OpMode_M17.cpp \
  $(addprefix openrtx/src/protocols/M17/, \
    Callsign.cpp DSP.cpp Demodulator.cpp FrameDecoder.cpp Golay.cpp \
    LinkSetupFrame.cpp M17Calls.c MetaText.cpp)
C2_DIR := $(OUT)/codec2
C2_LIB := $(addprefix src/, lpc.c nlp.c phase.c quantise.c postfilter.c \
    codec2.c codec2_fft.c lsp.c sine.c interp.c kiss_fft.c kiss_fftr.c \
    newamp1.c codebook.c codebookd.c pack.c codebooknewamp1.c \
    codebooknewamp1_energy.c)
C2_INCS := -isystem $(C2_DIR) -isystem $(C2_DIR)/src
C2_DEFS := -DCODEC2_MODE_EN_DEFAULT=0 -DFREEDV_MODE_EN_DEFAULT=0 \
    -DCODEC2_MODE_3200_EN=1 -DNDEBUG '-Dexit(n)=__builtin_trap()'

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
    TetraActivity.c TetraCalls.c TetraConfig.c TetraDemod.c TetraFilter.c \
    TetraFocus.c TetraFollow.c TetraHunt.c TetraIds.c TetraRestore.c \
    TetraSpeech.c TetraStatus.c)
# Without the files for direct mode, the uplink and decryption
TETRA_LIB := $(addprefix libtetra/src/, \
    common.c tmo_rx.c l1/burst.c l1/l1.c l2/coding.c l2/conv.c l2/lmac.c \
    l2/speech.c l2/tmo_mac.c l3/lip.c l3/sds.c l3/tmo_l3.c l3/tmo_mle.c \
    util/bits.c) \
  $(addprefix openacelp/src/, oa_bits.c oa_dec.c oa_dsp.c oa_tables_tetra.c)
# Here, not in hwconfig.h: the demodulator is built without that
TETRA_DEFS := -DCONFIG_TETRA -DTETRA_DEMOD_CTX_SIZE=64
TETRA_INCS := -isystem $(TETRA_DIR)/config -isystem $(TETRA_DIR)/libtetra/include \
    -isystem $(TETRA_DIR)/openacelp/include
endif

CPU := -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
# Short lists, for the RAM: 4 keys, 4 frequencies found, 16 tried first, 16 trunked channels. newlib's own thread types give way to those of our pthread.h
DEFS := -D_SYS__PTHREADTYPES_H_ -DPLATFORM_RT950 -DFONT_UBUNTU_REGULAR -DCONFIG_CHLIST -DKEYRING_MAX_ENTRIES=4 -DSCAN_FOUND_MAX=4 -DFCSWEEP_LIST_MAX=16 -DDMR_TRUNK_LISTED=16 -DDMR_TRUNK_LEARNT=16 -DMBE_STATIC -DGIT_VERSION='"$(VERSION)"' $(TETRA_DEFS)
INCS := $(addprefix -I$(ROOT)/, platform/targets/rt950 platform/mcu/AT32F403A \
    openrtx/include platform lib/mbelib-neo/include lib/QRCode/include lib/minmea/include) $(TETRA_INCS) $(C2_INCS)
FLAGS := $(CPU) -Os -g -ffunction-sections -fdata-sections -fno-common \
    -Wall -Wno-format-truncation $(DEFS) $(INCS) -MMD -MP
CFLAGS := $(FLAGS) -std=gnu17
CXXFLAGS := $(FLAGS) -std=gnu++17 -fno-exceptions -fno-rtti -fno-threadsafe-statics \
    -fno-use-cxa-atexit
LDFLAGS := $(CPU) -T$(ROOT)/platform/targets/rt950/rt950.ld -nostartfiles \
    --specs=nosys.specs -Wl,--gc-sections \
    -Wl,-Map=$(OUT)/super950.map -Wl,--no-warn-rwx-segments

OBJ := $(addprefix $(OUT)/, $(addsuffix .o, $(SRC))) \
    $(addprefix $(TETRA_DIR)/, $(addsuffix .o, $(TETRA_LIB))) \
    $(addprefix $(C2_DIR)/, $(addsuffix .o, $(C2_LIB)))

all: $(OUT)/super950.BTF

$(addprefix $(OUT)/, $(addsuffix .o, $(MBE_FLOAT) $(MBE_DOUBLE))): \
    CFLAGS := $(CFLAGS) $(MBE_FLAGS)
$(addprefix $(OUT)/, $(addsuffix .o, $(MBE_FLOAT))): \
    CFLAGS += -include $(ROOT)/$(MBE)/openrtx_float.h -fsingle-precision-constant

ifeq ($(TETRA),1)
$(TETRA_DIR)/fetched: $(ROOT)/scripts/rt950/fetch_tetra.sh
	sh $< $(TETRA_DIR)

$(OBJ): | $(TETRA_DIR)/fetched

$(TETRA_DIR)/%.c.o: $(OUT)/flags $(TETRA_DIR)/fetched
	$(CROSS)gcc $(CFLAGS) -w -I$(TETRA_DIR)/libtetra/src -c $(TETRA_DIR)/$*.c -o $@
endif

$(C2_DIR)/fetched: $(ROOT)/scripts/rt950/fetch_codec2.sh
	sh $< $(C2_DIR)

$(OBJ): | $(C2_DIR)/fetched

# Its memory from core/codec2_pool.h, and all of it in single precision
$(C2_DIR)/%.c.o: $(OUT)/flags $(C2_DIR)/fetched
	$(CROSS)gcc $(CFLAGS) -O2 -w $(C2_DEFS) -fsingle-precision-constant \
	    -include $(ROOT)/openrtx/include/core/codec2_pool_alloc.h \
	    -include $(ROOT)/$(MBE)/openrtx_float.h \
	    -c $(C2_DIR)/$*.c -o $@

$(OUT)/%.c.o: $(ROOT)/%.c $(OUT)/flags
	@mkdir -p $(@D)
	$(CROSS)gcc $(CFLAGS) -c $< -o $@

$(OUT)/%.cpp.o: $(ROOT)/%.cpp $(OUT)/flags
	@mkdir -p $(@D)
	$(CROSS)g++ $(CXXFLAGS) -c $< -o $@

$(OUT)/%.S.o: $(ROOT)/%.S $(OUT)/flags
	@mkdir -p $(@D)
	$(CROSS)gcc $(FLAGS) -c $< -o $@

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
