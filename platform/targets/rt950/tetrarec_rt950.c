/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * A few seconds of the TETRA receiver's raw input, to work out from a real
 * signal why it does not decode: recorded into the SPI flash, where the saved
 * pictures are (they are lost), and sent over the programming cable (UART4,
 * PC10, 115200) to scripts/rt950/get_tetra_rec.py.
 *
 * The UI asks; everything else happens in the RTX thread, a step at a time.
 */

#include <string.h>
#include "at32f403a.h"
#include "drivers/GPIO/gpio_at32.h"
#include "hwconfig.h"
#include "rt950_flash.h"

#define REC_AT RT950_PICTURES
#define REC_SIZE 0x50000u
#define REC_SECTOR 4096u
#define REC_SAMPLES ((REC_SIZE - REC_SECTOR) / 2)

#define TDBE (1u << 7)
#define TDC (1u << 6)
#define APB1_HZ 60000000u

struct recHeader {
    char magic[4];
    uint32_t samples;
    uint32_t rate;
    uint32_t freq;
    int32_t rssi;
    uint16_t regs[4]; /* BK4829's REG_43, 47, 2B and 48 as read back */
    uint32_t gaps;    /* Blocks of samples lost while recording */
    uint32_t sum;     /* Of the samples' bytes */
};

static volatile uint8_t asked; /* 1 record, 2 send */
static volatile uint8_t state;
static volatile uint32_t done; /* Sectors, samples or bytes */
static struct recHeader head;
static uint8_t chunk[256];

static bool flashOk(int r)
{
    if (r != 0) {
        if (state == REC_SENDING)
            rt950_cableLend(false);
        state = REC_FAILED;
    }
    return r == 0;
}

static bool stored(struct recHeader *h)
{
    return rt950Flash_ops.read(NULL, REC_AT, h, sizeof(*h)) == 0
        && memcmp(h->magic, "TRC1", 4) == 0 && h->samples <= REC_SAMPLES;
}

static void send(const void *data, size_t len)
{
    const uint8_t *p = data;
    while (len-- > 0) {
        while (!(UART4_STS & TDBE))
            ;
        UART4_DT = *p++;
    }
}

void tetraRec_ask(uint8_t what)
{
    if (state != REC_ERASING && state != REC_RECORDING && state != REC_SENDING)
        asked = what;
}

void tetraRec_cancel(void)
{
    asked = 0;
    if (state == REC_SENDING)
        rt950_cableLend(false);
    if (state == REC_ERASING || state == REC_RECORDING || state == REC_SENDING)
        state = REC_IDLE;
}

enum tetraRecState tetraRec_state(uint8_t *percent)
{
    const uint32_t of = state == REC_ERASING   ? REC_SIZE / REC_SECTOR
                      : state == REC_RECORDING ? REC_SAMPLES
                      : state == REC_SENDING   ? head.samples * 2
                                               : 0;
    if (percent != NULL)
        *percent = of != 0 ? (uint8_t)((uint64_t)done * 100 / of) : 0;
    return state;
}

bool tetraRec_step(uint32_t freq, int32_t rssi)
{
    const uint8_t what = asked;
    if (what != 0) {
        asked = 0;
        done = 0;
        if (what == 1) {
            memset(&head, 0, sizeof(head));
            head.rate = 48000;
            head.freq = freq;
            head.rssi = rssi;
            rt950_tetraRegs(head.regs);
            state = REC_ERASING;
        } else if (stored(&head)) {
            rt950_cableLend(true);
            CRM_APB1EN |= 1u << 19;
            gpioDev_setMode(&GpioC, 10, ALTERNATE);
            UART4_CTRL1 = 0;
            UART4_BAUDR = (APB1_HZ + 115200 / 2) / 115200;
            UART4_CTRL1 = (1u << 13) | (1u << 3);
            send(&head, sizeof(head));
            state = REC_SENDING;
        } else {
            state = REC_NONE;
        }
    }

    if (state == REC_ERASING) {
        if (flashOk(rt950Flash_ops.erase(NULL, REC_AT + done * REC_SECTOR,
                                         REC_SECTOR))
            && ++done == REC_SIZE / REC_SECTOR) {
            done = 0;
            state = REC_RECORDING;
        }
        return true;
    }
    if (state == REC_SENDING) {
        const uint32_t left = head.samples * 2 - done;
        const uint32_t n = left < sizeof(chunk) ? left : sizeof(chunk);
        if (flashOk(rt950Flash_ops.read(NULL, REC_AT + REC_SECTOR + done,
                                        chunk, n))) {
            send(chunk, n);
            done += n;
            if (done == head.samples * 2) {
                while (!(UART4_STS & TDC))
                    ;
                rt950_cableLend(false);
                state = REC_SENT;
            }
        }
        return true;
    }
    return false;
}

bool tetraRec_add(const int16_t *samples, size_t len)
{
    if (state != REC_RECORDING)
        return false;
    if (samples == NULL) {
        /* Before the first block, only what piled up while erasing */
        if (done != 0)
            head.gaps++;
        return true;
    }
    if (len > REC_SAMPLES - done)
        len = REC_SAMPLES - done;
    for (size_t i = 0; i < len; i++)
        head.sum += (uint8_t)samples[i] + (uint8_t)((uint16_t)samples[i] >> 8);
    if (!flashOk(rt950Flash_ops.write(NULL, REC_AT + REC_SECTOR + done * 2,
                                      samples, len * 2)))
        return true;
    done += len;
    if (done == REC_SAMPLES) {
        head.samples = done;
        memcpy(head.magic, "TRC1", 4);
        if (flashOk(rt950Flash_ops.write(NULL, REC_AT, &head, sizeof(head))))
            state = REC_SAVED;
    }
    return true;
}
