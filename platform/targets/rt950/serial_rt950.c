/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The serial ports to a computer: UART4, the programming cable (PC10, PC11),
 * and USART1, the Bluetooth module (PA9, PA10; its power PB9). By interrupt,
 * the only two this port uses. The handlers touch nothing of the kernel's.
 *
 * One port sends at a time, straight from the caller's packet: the seven
 * bits of each character are taken out of it as they go. On the cable the
 * handler puts the speaker's sound between those packets by itself: the
 * thread that hands them over may wait long while a digital mode works.
 */

#include "at32f403a.h"
#include "../c62/pclink_c62.h"
#include "hwconfig.h"

#define APB_HZ 60000000u /* Both buses */

#define STS_ERRORS 0x0Bu /* Parity, framing, overrun */
#define STS_RDBF (1u << 5)
#define STS_TDC (1u << 6)
#define STS_TDBE (1u << 7)
#define CTRL_RECEIVE ((1u << 13) | (1u << 5) | (1u << 3) | (1u << 2))
#define CTRL_TDBEIEN (1u << 7)

#define RX_RING 128 /* 11 ms at 115200 baud: a command, or two */

static const struct {
    struct usart *uart;
    uint8_t irq;
    const struct gpioDev *port;
    uint8_t tx, rx;
} hw[SERIAL_PORTS] = {
    [SERIAL_CABLE] = { UART4, 52, &GpioC, 10, 11 },
    [SERIAL_BLUETOOTH] = { USART1, 37, &GpioA, 9, 10 },
};
static const struct gpioPin btPower = { &GpioB, 9 };

static struct {
    uint8_t ring[RX_RING];
    volatile uint8_t head, tail;
} rx[SERIAL_PORTS];

static const uint8_t magic[4] = { 0xDA, 0xA5, 0xBE, 0xC3 };
static struct {
    const uint8_t *data;  /* What is being sent */
    size_t len;           /* Of data, bytes */
    volatile size_t sent; /* Characters, the magic's too */
    size_t stop;          /* The burst ends here */
    size_t total;
    bool audio; /* It is the sound's */
    /* The caller's packet, until it is sent */
    const uint8_t *volatile packet;
    size_t packetLen;
} tx;

static volatile bool cableLent; /* Another sends on it: hands off */

static uint8_t nextCharacter(void)
{
    const size_t at = tx.sent;
    if (at < sizeof(magic))
        return magic[at];
    const size_t bit = (at - sizeof(magic)) * 7;
    const size_t i = bit / 8;
    uint32_t v = tx.data[i];
    if (i + 1 < tx.len)
        v |= (uint32_t)tx.data[i + 1] << 8;
    return (uint8_t)(0x80 | ((v >> (bit % 8)) & 0x7F));
}

/** What was being sent is out: the next. @return false for none */
static bool nextPacket(enum rt950Serial port)
{
    if (tx.data != NULL) {
        if (tx.audio)
            pclink_audioSent();
        else
            tx.packet = NULL;
        tx.data = NULL;
    }
    tx.audio = false;
    if (port == SERIAL_CABLE) {
        tx.data = pclink_audioNext(&tx.len);
        tx.audio = tx.data != NULL;
    }
    if (tx.data == NULL) {
        tx.data = tx.packet;
        tx.len = tx.packetLen;
    }
    tx.sent = tx.stop = tx.total = 0;
    if (tx.data == NULL)
        return false;
    tx.total = sizeof(magic) + (tx.len * 8 + 6) / 7;
    if (port == SERIAL_CABLE)
        tx.stop = tx.total;
    return true;
}

static void interrupt(enum rt950Serial port)
{
    struct usart *u = hw[port].uart;
    const uint32_t sts = u->sts;
    if (sts & (STS_RDBF | STS_ERRORS)) {
        /* Reading it clears the errors too */
        const uint8_t c = (uint8_t)u->dt;
        const uint8_t next = (uint8_t)((rx[port].head + 1) % RX_RING);
        if (next != rx[port].tail) {
            rx[port].ring[rx[port].head] = (sts & STS_ERRORS) ? 0 : c;
            rx[port].head = next;
        }
    }
    if ((u->ctrl1 & CTRL_TDBEIEN) && (sts & STS_TDBE)) {
        if (tx.sent >= tx.total)
            nextPacket(port);
        if (tx.sent < tx.stop) {
            u->dt = nextCharacter();
            tx.sent++;
        } else {
            u->ctrl1 &= ~CTRL_TDBEIEN;
        }
    }
}

void UART4_Handler(void)
{
    interrupt(SERIAL_CABLE);
}

void USART1_Handler(void)
{
    interrupt(SERIAL_BLUETOOTH);
}

void rt950_serialStart(enum rt950Serial port, uint32_t baud)
{
    struct usart *u = hw[port].uart;
    if (port == SERIAL_CABLE) {
        CRM_APB1EN |= 1u << 19;
    } else {
        CRM_APB2EN |= 1u << 14;
        gpioPin_set(&btPower);
    }
    u->ctrl1 = 0;
    u->baudr = (APB_HZ + baud / 2) / baud;
    gpioDev_setMode(hw[port].port, hw[port].rx, INPUT_PULL_UP);
    u->ctrl1 = CTRL_RECEIVE;
    /* Its own only once it sends ones: the line never dips */
    gpioDev_setMode(hw[port].port, hw[port].tx, ALTERNATE);
    NVIC_ISER(hw[port].irq / 32) = 1u << (hw[port].irq % 32);
}

void rt950_serialStop(enum rt950Serial port)
{
    hw[port].uart->ctrl1 = 0;
    /* Not feeding what is on the other end through its input */
    gpioDev_setMode(hw[port].port, hw[port].tx, INPUT_PULL_DOWN);
    gpioDev_setMode(hw[port].port, hw[port].rx, INPUT_PULL_DOWN);
    if (port == SERIAL_BLUETOOTH)
        gpioPin_clear(&btPower);
    rt950_serialReset();
    rx[port].tail = rx[port].head;
}

int rt950_serialRead(enum rt950Serial port)
{
    const uint8_t tail = rx[port].tail;
    if (tail == rx[port].head)
        return -1;
    const uint8_t c = rx[port].ring[tail];
    rx[port].tail = (uint8_t)((tail + 1) % RX_RING);
    return c;
}

void rt950_serialSend(enum rt950Serial port, const uint8_t *data, size_t len)
{
    tx.packetLen = len;
    __asm__ volatile("" ::: "memory");
    tx.packet = data;
    if (port == SERIAL_CABLE)
        rt950_serialWake();
}

void rt950_serialReset(void)
{
    for (int p = 0; p < SERIAL_PORTS; p++)
        hw[p].uart->ctrl1 &= ~CTRL_TDBEIEN;
    tx.data = tx.packet = NULL;
    tx.sent = tx.stop = tx.total = 0;
}

void rt950_serialWake(void)
{
    if (cableLent)
        return;
    /* If the handler turns it off meanwhile, it only runs once more */
    hw[SERIAL_CABLE].uart->ctrl1 |= CTRL_TDBEIEN;
}

void rt950_serialBurst(enum rt950Serial port, size_t max)
{
    if (tx.sent >= tx.total && !nextPacket(port))
        return;
    const size_t left = tx.total - tx.sent;
    tx.stop = tx.sent + (left < max ? left : max);
    __asm__ volatile("" ::: "memory");
    hw[port].uart->ctrl1 |= CTRL_TDBEIEN;
}

bool rt950_serialBusy(void)
{
    return tx.packet != NULL;
}

bool rt950_serialIdle(enum rt950Serial port)
{
    return tx.sent >= tx.stop && (hw[port].uart->sts & STS_TDC) != 0;
}

void rt950_cableLend(bool lent)
{
    struct usart *u = hw[SERIAL_CABLE].uart;
    cableLent = lent;
    if (lent) {
        /* No interrupts from it: the borrower polls */
        u->ctrl1 = 0;
    } else if (CRM_APB1EN & (1u << 19)) {
        u->baudr = (APB_HZ + CABLE_BAUD / 2) / CABLE_BAUD;
        u->ctrl1 = CTRL_RECEIVE;
        rt950_serialWake(); /* What was held back */
    }
}
