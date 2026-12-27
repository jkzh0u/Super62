/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Radtel RT-950 Pro nonvolatile memory, as the C62's (nvmem_c62.c): settings
 * and VFO in an emulated EEPROM, then the saved channels, in a part of the
 * SPI flash that no other firmware of this radio uses (rt950_flash.h).
 */

#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "interfaces/nvmem.h"
#include "core/chlist.h"
#include "core/crc.h"
#include "core/memch.h"
#include "core/nvmem_access.h"
#include "core/pictures.h"
#include "core/replay.h"
#include "core/nvmem_device.h"
#include "core/utils.h"
#include "drivers/NVM/eeep.h"
#include "hwconfig.h"
#include "rt950_flash.h"
#include "core/pictures.h"
#include "rtx/rtx.h"

#define BUILD_ASSERT _Static_assert

#define EEEP_SIZE (16 * 1024)

/* eeep record ids. The settings are not in 0x0002, as on the C62: test builds
 * left some there with their fields in other places */
#define EEEP_VFO 0x0001
#define EEEP_SETTINGS 0x0004
/* A record holds 254 bytes: what the settings have past those */
#define EEEP_SETTINGS_MORE 0x0005
#define EEEP_RECORD_MAX 254
#define SETTINGS_FIRST \
    (sizeof(settings_t) < EEEP_RECORD_MAX ? sizeof(settings_t) \
                                          : EEEP_RECORD_MAX)
#define SETTINGS_MORE (sizeof(settings_t) - SETTINGS_FIRST)

static const struct nvmInfo eflashInfo = {
    .write_size = 1,
    .erase_size = 4096,
    .erase_cycles = 100000,
    .device_info = NVM_FLASH | NVM_WRITE | NVM_ERASE,
};
static const struct nvmDevice eflash = {
    .priv = NULL,
    .ops = &rt950Flash_ops,
    .info = &eflashInfo,
};
EEEP_DEVICE_DEFINE(eeep)

static const struct nvmPartition memPartitions[] = {
    {
        .offset = RT950_STORE,
        .size = EEEP_SIZE,
    },
};

static const struct nvmDescriptor memAreas[] = {
    {
        .name = "SPI flash",
        .dev = &eflash,
        .baseAddr = 0x00000000,
        .size = 0x400000,
        .nbPart = ARRAY_SIZE(memPartitions),
        .partitions = memPartitions,
    },
    {
        .name = "Virtual EEPROM",
        .dev = &eeep,
        .baseAddr = 0x00000000,
        .size = 0xFFFFFFFF,
        .nbPart = 0,
        .partitions = NULL,
    },
};

const struct nvmTable nvmTab = {
    .areas = memAreas,
    .nbAreas = ARRAY_SIZE(memAreas),
};

#define MEMCH_BANK_SIZE (8 * 1024)
#define MEMCH_BANK0 (RT950_STORE + EEEP_SIZE)
#define MEMCH_MAGIC 0x48434d4fu /* "OMCH", the C62's */
#define MEMCH_VERSION 1

BUILD_ASSERT(SETTINGS_MORE <= EEEP_RECORD_MAX, "settings too large to save");
BUILD_ASSERT(MEMCH_BANK0 + 2 * MEMCH_BANK_SIZE <= RT950_STORE_END,
             "saved channels outside the store");

#include "drivers/NVM/memch_flash.h"

#ifdef CONFIG_NXDN_RX
/* The NXDN trunk table, after them */
#define NXDN_BANK_SIZE (4 * 1024)
#define NXDN_BANK0 (MEMCH_BANK0 + 2 * MEMCH_BANK_SIZE)
#define NXDN_MAGIC 0x4e44584eu /* "NXDN", the C62's */
#define NXDN_SCRATCH __attribute__((section(CONFIG_DMR_SECTION)))

BUILD_ASSERT(NXDN_BANK0 + 2 * NXDN_BANK_SIZE <= RT950_STORE_END,
             "NXDN table outside the store");

#include "drivers/NVM/nxdn_flash.h"
#endif

#ifdef CONFIG_MEMZONE
/* Then the zones */
#define MEMZONE_BANK_SIZE (4 * 1024)
#define MEMZONE_BANK0 (RT950_STORE + 0xA000)
#define MEMZONE_MAGIC 0x4e5a4d4fu /* "OMZN" */

BUILD_ASSERT(MEMZONE_BANK0 >= NXDN_BANK0 + 2 * NXDN_BANK_SIZE
                 && MEMZONE_BANK0 + 2 * MEMZONE_BANK_SIZE <= RT950_STORE_END,
             "zones outside their place in the store");

#include "drivers/NVM/memzone_flash.h"
#endif

#ifdef CONFIG_PLACES
/* Where channels are, and the satellites' orbits */
#define PLACES_BANK0 RT950_PLACES
#define SATS_BANK0 RT950_SATS

BUILD_ASSERT(MEMZONE_BANK0 + 2 * MEMZONE_BANK_SIZE <= RT950_SATS
                 && RT950_SATS + 2 * 4096u <= RT950_PLACES
                 && RT950_PLACES + 2 * 4096u <= RT950_STORE_END,
             "places or satellites outside their place in the store");

#include "drivers/NVM/places_flash.h"
#endif

#ifdef CONFIG_REPLAY_SAVED
/* The calls saved (core/replay.h), in the media area */
#define REPLAY_STORE RT950_CALLS
#define REPLAY_STORE_SIZE (REPLAY_STORE_SECTORS * REPLAY_STORE_SECTOR)

BUILD_ASSERT(REPLAY_STORE + REPLAY_STORE_SIZE <= RT950_PICTURES,
             "saved calls outside their place");

bool replayStore_read(uint32_t at, void *data, size_t len)
{
    return at + len <= REPLAY_STORE_SIZE
        && rt950Flash_ops.read(&eflash, REPLAY_STORE + at, data, len) == 0;
}

bool replayStore_write(uint32_t at, const void *data, size_t len)
{
    return at + len <= REPLAY_STORE_SIZE
        && rt950Flash_ops.write(&eflash, REPLAY_STORE + at, data, len) == 0;
}

bool replayStore_erase(unsigned sector)
{
    return sector < REPLAY_STORE_SECTORS
        && rt950Flash_ops.erase(&eflash,
                                REPLAY_STORE + sector * REPLAY_STORE_SECTOR,
                                REPLAY_STORE_SECTOR)
               == 0;
}
#endif

#ifdef CONFIG_SAVED_PICTURES
/* The pictures saved (core/pictures.h), in the media area */
BUILD_ASSERT(RT950_PICTURES + PICTURES_MAX * PICTURE_SLOT <= RT950_MEDIA_END,
             "saved pictures outside their place");

bool pictureStore_read(uint32_t at, void *data, size_t len)
{
    return rt950Flash_ops.read(&eflash, RT950_PICTURES + at, data, len) == 0;
}

bool pictureStore_write(uint32_t at, const void *data, size_t len)
{
    return rt950Flash_ops.write(&eflash, RT950_PICTURES + at, data, len) == 0;
}

bool pictureStore_erase(unsigned slot)
{
    return rt950Flash_ops.erase(&eflash, RT950_PICTURES + slot * PICTURE_SLOT,
                                PICTURE_SLOT)
        == 0;
}
#endif

/* CRCs of what is stored, to skip writes of unchanged data */
static uint16_t settingsCrc;
static uint16_t vfoCrc;
static bool ready;

void nvm_init()
{
    ready = eeep_init(&eeep, 0, 0) == 0;
    memchLoad();
#ifdef CONFIG_MEMZONE
    memzoneLoad();
#endif
}

void nvm_terminate()
{
    eeep_terminate(&eeep);
}

void nvm_readCalibData(void *buf)
{
    (void)buf;
}

void nvm_readHwInfo(hwInfo_t *info)
{
    (void)info;
}

int nvm_readVfoChannelData(channel_t *channel)
{
    if (!ready)
        return -1;

    memset(channel, 0x00, sizeof(channel_t));
    if (nvm_read(1, 0, EEEP_VFO, channel, sizeof(channel_t)) < 0)
        return -1;

    vfoCrc = crc_ccitt(channel, sizeof(channel_t));
    return 0;
}

int nvm_readSettings(settings_t *settings)
{
    if (!ready)
        return -1;

    memset(settings, 0x00, sizeof(settings_t));
    if (nvm_read(1, 0, EEEP_SETTINGS, settings, SETTINGS_FIRST) < 0)
        return -1;
    /* Not there if they were saved before they were this many: zero */
    if (SETTINGS_MORE > 0)
        nvm_read(1, 0, EEEP_SETTINGS_MORE,
                 (uint8_t *)settings + SETTINGS_FIRST, SETTINGS_MORE);

    settingsCrc = crc_ccitt(settings, sizeof(settings_t));
    return 0;
}

int nvm_writeSettings(const settings_t *settings)
{
    if (!ready)
        return -1;

    uint16_t crc = crc_ccitt(settings, sizeof(settings_t));
    if (crc == settingsCrc)
        return 0;
    if (nvm_write(1, 0, EEEP_SETTINGS, settings, SETTINGS_FIRST) < 0)
        return -1;
    if (SETTINGS_MORE > 0
        && nvm_write(1, 0, EEEP_SETTINGS_MORE,
                     (const uint8_t *)settings + SETTINGS_FIRST,
                     SETTINGS_MORE) < 0)
        return -1;

    settingsCrc = crc;
    return 0;
}

int nvm_writeSettingsAndVfo(const settings_t *settings, const channel_t *vfo)
{
    if (!ready)
        return -1;

    uint16_t crc = crc_ccitt(vfo, sizeof(channel_t));
    if (crc != vfoCrc) {
        if (nvm_write(1, 0, EEEP_VFO, vfo, sizeof(channel_t)) < 0)
            return -1;
        vfoCrc = crc;
    }

    return nvm_writeSettings(settings);
}
