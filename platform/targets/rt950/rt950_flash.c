/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <stdbool.h>
#include "at32f403a.h"
#include "drivers/GPIO/gpio_at32.h"
#include "interfaces/delays.h"
#include "rt950_flash.h"
#include <pthread.h>

#define SECTOR 4096u
#define PAGE 256u

#define CMD_WRITE_ENABLE 0x06
#define CMD_ID 0x9f
#define CMD_STATUS 0x05
#define CMD_READ 0x03
#define CMD_PROGRAM 0x02
#define CMD_ERASE_SECTOR 0x20
#define CMD_WAKE 0xAB

static const struct gpioPin cs = { &GpioB, 12 };
static pthread_mutex_t mutex;

static uint8_t xfer(uint8_t out)
{
    while (!(SPI2_STS & (1u << 1)))
        ;
    SPI2_DT = out;
    while (!(SPI2_STS & (1u << 0)))
        ;
    return (uint8_t)SPI2_DT;
}

static void command(uint8_t cmd)
{
    gpioPin_clear(&cs);
    xfer(cmd);
    gpioPin_set(&cs);
}

static void begin(uint8_t cmd, uint32_t address)
{
    gpioPin_clear(&cs);
    xfer(cmd);
    xfer((uint8_t)(address >> 16));
    xfer((uint8_t)(address >> 8));
    xfer((uint8_t)address);
}

/* Until it has written or erased: a sector takes 45 ms, 400 ms at most */
static int finish(void)
{
    for (int i = 0; i < 1000; i++) {
        gpioPin_clear(&cs);
        xfer(CMD_STATUS);
        uint8_t status = xfer(0xff);
        gpioPin_set(&cs);
        if ((status & 1) == 0)
            return 0;
        if (i < 100)
            delayUs(20);
        else
            delayMs(1);
    }
    return -EIO;
}

uint32_t rt950Flash_id(void)
{
    uint32_t id = 0;
    pthread_mutex_lock(&mutex);
    gpioPin_clear(&cs);
    xfer(CMD_ID);
    for (int i = 0; i < 3; i++)
        id = id << 8 | xfer(0xff);
    gpioPin_set(&cs);
    pthread_mutex_unlock(&mutex);
    return id;
}

static bool writable(uint32_t address, size_t len)
{
    return (address >= RT950_STORE && address <= RT950_STORE_END
            && len <= RT950_STORE_END - address)
        || (address >= RT950_MEDIA && address <= RT950_MEDIA_END
            && len <= RT950_MEDIA_END - address);
}

static int flashRead(const struct nvmDevice *dev, uint32_t address, void *data,
                     size_t len)
{
    (void)dev;
    uint8_t *p = data;
    pthread_mutex_lock(&mutex);
    begin(CMD_READ, address);
    while (len-- > 0)
        *p++ = xfer(0xff);
    gpioPin_set(&cs);
    pthread_mutex_unlock(&mutex);
    return 0;
}

static int flashWrite(const struct nvmDevice *dev, uint32_t address,
                      const void *data, size_t len)
{
    (void)dev;
    const uint8_t *p = data;
    int ret = 0;
    if (!writable(address, len))
        return -EPERM;
    pthread_mutex_lock(&mutex);
    while (len > 0 && ret == 0) {
        size_t n = PAGE - (address % PAGE);
        if (n > len)
            n = len;
        command(CMD_WRITE_ENABLE);
        begin(CMD_PROGRAM, address);
        for (size_t i = 0; i < n; i++)
            xfer(*p++);
        gpioPin_set(&cs);
        ret = finish();
        address += n;
        len -= n;
    }
    pthread_mutex_unlock(&mutex);
    return ret;
}

static int flashErase(const struct nvmDevice *dev, uint32_t address,
                      size_t size)
{
    (void)dev;
    int ret = 0;
    if (!writable(address, size) || address % SECTOR != 0
        || size % SECTOR != 0)
        return -EPERM;
    pthread_mutex_lock(&mutex);
    while (size > 0 && ret == 0) {
        command(CMD_WRITE_ENABLE);
        begin(CMD_ERASE_SECTOR, address);
        gpioPin_set(&cs);
        ret = finish();
        address += SECTOR;
        size -= SECTOR;
    }
    pthread_mutex_unlock(&mutex);
    return ret;
}

const struct nvmOps rt950Flash_ops = {
    .read = flashRead,
    .write = flashWrite,
    .erase = flashErase,
    .sync = NULL,
};

void rt950Flash_init(void)
{
    pthread_mutex_init(&mutex, NULL);
    gpioPin_set(&cs);
    gpioPin_setMode(&cs, OUTPUT);
    gpioDev_setMode(&GpioB, 13, ALTERNATE);
    gpioDev_setMode(&GpioB, 14, INPUT_PULL_UP);
    gpioDev_setMode(&GpioB, 15, ALTERNATE);
    /* Master, mode 0, software CS, 60 MHz / 4 */
    SPI2_CTRL2 = 0;
    SPI2_CTRL1 = (1u << 2) | (1u << 3) | (1u << 8) | (1u << 9) | (1u << 6);
    command(CMD_WAKE);
    delayUs(30);
}
