# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Super950: this firmware for the Radtel RT-950 Pro. See README.md.
#
#   make -C platform/targets/rt950 -j
#
# Needs arm-none-eabi-gcc with newlib and python3.

ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../../..)
OUT ?= $(ROOT)/build_rt950
CROSS ?= arm-none-eabi-
VERSION ?= $(shell git -C $(ROOT) describe --always --dirty 2>/dev/null || echo unknown)

SRC := $(addprefix openrtx/src/core/, \
    audio_path.cpp audio_stream.c battery.c chlist.c cps.c crc.c datetime.c \
    fast_copy.c graphics.c graphics_scaled.c heard.c input.c nvmem_access.c \
    openrtx.c roger_beep.c scan_skip.c spectrum.c \
    state.c threads.c tone_scan.c utils.c voicePrompts.c \
    voicePromptUtils.c voicePromptData.S) \
  $(addprefix openrtx/src/rtx/, rtx.cpp OpMode_FM.cpp) \
  $(addprefix openrtx/src/ui/default/, \
    ui.c ui_main.c ui_menu.c ui_modes.c ui_strings.c ui_tall.c) \
  lib/QRCode/qrcode.c \
  $(addprefix platform/drivers/, \
    CPS/cps_io_builtin.c GPIO/gpio_at32.c NVM/eeep.c NVM/nvmem_rt950.c \
    baseband/BK4819.c baseband/radio_rt950.cpp display/display_rt950.c \
    keyboard/keyboard_rt950.c) \
  $(addprefix platform/mcu/AT32F403A/, kernel.c startup.c) \
  $(addprefix platform/targets/rt950/, \
    main.c platform.c audio_rt950.c rt950_flash.c stubs.c)

CPU := -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
# newlib's own thread types give way to those of our pthread.h
DEFS := -D_SYS__PTHREADTYPES_H_ -DPLATFORM_RT950 -DFONT_UBUNTU_REGULAR -DCONFIG_CHLIST -DGIT_VERSION='"$(VERSION)"'
INCS := $(addprefix -I$(ROOT)/, platform/targets/rt950 platform/mcu/AT32F403A \
    openrtx/include platform lib/QRCode/include lib/minmea/include)
FLAGS := $(CPU) -Os -g -ffunction-sections -fdata-sections -fno-common \
    -Wall -Wno-format-truncation $(DEFS) $(INCS) -MMD -MP
CFLAGS := $(FLAGS) -std=gnu17
CXXFLAGS := $(FLAGS) -std=gnu++17 -fno-exceptions -fno-rtti -fno-threadsafe-statics \
    -fno-use-cxa-atexit
LDFLAGS := $(CPU) -T$(ROOT)/platform/targets/rt950/rt950.ld -nostartfiles \
    --specs=nosys.specs -Wl,--gc-sections \
    -Wl,-Map=$(OUT)/super950.map -Wl,--no-warn-rwx-segments

OBJ := $(addprefix $(OUT)/, $(addsuffix .o, $(SRC)))

all: $(OUT)/super950.BTF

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
