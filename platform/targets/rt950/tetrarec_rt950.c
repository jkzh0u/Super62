/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Half a second of the TETRA receiver's raw input, to work out from a real
 * signal why it does not decode: recorded into the SPI flash's store, the
 * converter's 12 bits packed two samples to three bytes, and sent over the programming cable (UART4,
 * PC10, 115200) to scripts/rt950/get_tetra_rec.py.
 *
 * The UI asks; everything else happens in the RTX thread, a step at a time.
 */

#include <string.h>
#include "at32f403a.h"
#include "drivers/GPIO/gpio_at32.h"
#include "hwconfig.h"
#include "rt950_flash.h"

#define REC_AT RT950_RECORD
#define REC_SIZE (RT950_STORE_END - RT950_RECORD)
#define REC_SECTOR 4096u
#define REC_DATA 256u /* The samples, after the header's page */
#define REC_SAMPLES ((REC_SIZE - REC_DATA) / 3 * 2)
#define CHUNK 128u /* Samples packed or sent at a time */

#define TDBE (1u << 7)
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
static bool sendIt; /* Once recorded: what 2 asks for */
static volatile uint32_t done; /* Sectors, samples or bytes */
static struct recHeader head;
static uint8_t chunk[CHUNK * 2];

static bool flashOk(int r)
{
    if (r != 0)
        state = REC_FAILED;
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
    sendIt = false;
    if (state == REC_ERASING || state == REC_RECORDING || state == REC_SENDING)
        state = REC_IDLE;
}

enum tetraRecState tetraRec_state(uint8_t *percent)
{
    const uint32_t of = state == REC_ERASING   ? REC_SIZE / REC_SECTOR
                      : state == REC_RECORDING ? REC_SAMPLES
                      : state == REC_SENDING   ? head.samples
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
        /* 2 records afresh before it sends, so that it never sends an
         * older try's; 3 is the sending itself */
        if (what != 3)
            sendIt = (what == 2);
        if (what != 3) {
            memset(&head, 0, sizeof(head));
            head.rate = 48000;
            uint8_t number, output;
            uint16_t filter;
            int8_t kHz;
            uint8_t dc = 0;
            rt950_tetraTry(&number, &filter, &output, &kHz, &dc);
            head.freq = freq + kHz * 1000; /* As tuned */
            head.rssi = rssi;
            rt950_tetraRegs(head.regs);
            state = REC_ERASING;
        } else if (stored(&head)) {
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
        const uint32_t left = head.samples - done;
        const uint32_t n = left < CHUNK ? left : CHUNK;
        uint8_t packed[CHUNK * 3 / 2];
        if (flashOk(rt950Flash_ops.read(NULL, REC_AT + REC_DATA + done * 3 / 2,
                                        packed, n * 3 / 2))) {
            /* As 16 bit again */
            for (size_t i = 0; i < n / 2; i++) {
                const uint8_t *p = &packed[i * 3];
                chunk[i * 4] = (uint8_t)(p[0] << 4);
                chunk[i * 4 + 1] = (uint8_t)(p[0] >> 4 | p[1] << 4);
                chunk[i * 4 + 2] = (uint8_t)(p[1] & 0xf0);
                chunk[i * 4 + 3] = p[2];
            }
            send(chunk, n * 2);
            done += n;
            if (done == head.samples)
                state = REC_SENT;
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
    len &= ~(size_t)1;
    while (len > 0) {
        const size_t n = len < CHUNK ? len : CHUNK;
        uint8_t packed[CHUNK * 3 / 2];
        for (size_t i = 0; i < n / 2; i++) {
            const uint16_t a = (uint16_t)*samples++ >> 4;
            const uint16_t b = (uint16_t)*samples++ >> 4;
            packed[i * 3] = (uint8_t)a;
            packed[i * 3 + 1] = (uint8_t)(a >> 8 | b << 4);
            packed[i * 3 + 2] = (uint8_t)(b >> 4);
            /* The sum of what will be sent */
            const uint16_t x = (uint16_t)(a << 4), y = (uint16_t)(b << 4);
            head.sum += (x & 0xff) + (x >> 8) + (y & 0xff) + (y >> 8);
        }
        if (!flashOk(rt950Flash_ops.write(NULL,
                                          REC_AT + REC_DATA + done * 3 / 2,
                                          packed, n * 3 / 2)))
            return true;
        done += n;
        len -= n;
    }
    if (done == REC_SAMPLES) {
        head.samples = done;
        memcpy(head.magic, "TRC1", 4);
        if (flashOk(rt950Flash_ops.write(NULL, REC_AT, &head, sizeof(head))))
            state = REC_SAVED;
        if (state == REC_SAVED && sendIt)
            asked = 3;
    }
    return true;
}
