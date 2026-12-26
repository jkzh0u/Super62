/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* When the RT-950 Pro may transmit, and with what (tx_cal_rt950.h) */

#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <vector>
#include "drivers/baseband/tx_cal_rt950.h"

static std::vector<uint8_t> sector;
static bool noisy;

static bool readFlash(uint32_t address, void *data, size_t len)
{
    REQUIRE(address >= TX_CAL_BASE);
    REQUIRE(address + len <= TX_CAL_BASE + sector.size());
    memcpy(data, &sector[address - TX_CAL_BASE], len);
    static uint8_t n;
    if (noisy)
        *static_cast<uint8_t *>(data) ^= (++n & 1);
    return true;
}

static void range(size_t at, uint8_t fromHigh, uint8_t fromLow, uint8_t toHigh,
                  uint8_t toLow)
{
    const uint8_t r[] = { 1, fromHigh, fromLow, toHigh, toLow };
    memcpy(&sector[at], r, sizeof(r));
}

/** Made up: every curve's drive tells which it is */
static void fill()
{
    noisy = false;
    sector.assign(0x1000, 0xFF);
    for (unsigned i = 0; i < 0x40; i++) {
        sector[i] = 180 + i % 16;
        sector[0x40 + i] = 120 + i % 16;
        sector[0x80 + i] = 60 + i % 16;
    }
    for (unsigned i = 0; i < 16; i++) {
        sector[0x190 + i] = 170 + i;
        sector[0x1A0 + i] = 110 + i;
        sector[0x1B0 + i] = 50 + i;
    }
    sector[0x0E0] = 0;
    sector[0x211] = 0x46;
    sector[0x212] = 0x3E;
    range(0x230, 0x01, 0x36, 0x01, 0x74);
    range(0x235, 0x04, 0x00, 0x04, 0x80);
    range(0x23A, 0x02, 0x20, 0x02, 0x25);
}

static enum txRefusal get(uint32_t hz, enum txLevel level = TX_HIGH,
                          uint8_t *drive = nullptr)
{
    struct txCal cal = {};
    const enum txRefusal r = txCal_get(readFlash, hz, level, &cal);
    if (drive != nullptr)
        *drive = cal.drive;
    if (r != TX_ALLOWED)
        REQUIRE(cal.drive == 0);
    return r;
}

TEST_CASE("Drive as the factory set it, by band and level")
{
    fill();
    uint8_t drive;
    REQUIRE(get(430000000, TX_HIGH, &drive) == TX_ALLOWED);
    REQUIRE(drive == 183);
    REQUIRE(get(439999999, TX_MID, &drive) == TX_ALLOWED);
    REQUIRE(drive == 123);
    REQUIRE(get(145500000, TX_LOW, &drive) == TX_ALLOWED);
    REQUIRE(drive == 65);
    REQUIRE(get(29600000, TX_HIGH, &drive) == TX_ALLOWED);
    REQUIRE(drive == 172);
    REQUIRE(get(52525000, TX_LOW, &drive) == TX_ALLOWED);
    REQUIRE(drive == 57);
    /* 1.25 m: low, whatever was asked for */
    REQUIRE(get(223500000, TX_HIGH, &drive) == TX_ALLOWED);
    REQUIRE(drive == 64);

    REQUIRE(txCal_level(1000) == TX_LOW);
    REQUIRE(txCal_level(2500) == TX_MID);
    REQUIRE(txCal_level(5000) == TX_HIGH);
}

TEST_CASE("Frequencies it does not transmit on")
{
    fill();
    /* Open everything: these stay closed */
    range(0x240, 0x00, 0x18, 0x09, 0x99);
    for (uint32_t hz : { 18000000u, 27205000u, 49900000u, 88000000u, 121500000u,
                         135999990u, 174000010u, 243000000u, 300000000u,
                         399999990u, 480000010u, 870000000u })
        REQUIRE(get(hz) == TX_OUT_OF_BAND);
    for (uint32_t hz : { 405975000u, 406025000u, 406100000u, 406125000u }) {
        REQUIRE(get(hz) == TX_EMERGENCY);
        REQUIRE(!txCal_inBand(hz));
    }
    REQUIRE(get(405974990) == TX_ALLOWED);

    /* What the factory did not open */
    fill();
    sector[0x235] = 0;
    REQUIRE(get(430000000) == TX_NOT_ENABLED);
    REQUIRE(get(145500000) == TX_ALLOWED);
}

TEST_CASE("No drive from a sector that makes no sense")
{
    sector.assign(0x1000, 0xFF);
    noisy = false;
    REQUIRE(get(430000000) == TX_NO_CAL);
    sector.assign(0x1000, 0);
    REQUIRE(get(430000000) != TX_ALLOWED);

    for (size_t at : { 0x03, 0x43, 0x83 }) {
        for (uint8_t bad : { 0x00, 0xFF }) {
            fill();
            sector[at] = bad;
            REQUIRE(get(430000000, TX_LOW) == TX_NO_CAL);
        }
    }
    fill();
    sector[0x83] = 200; /* Low above high */
    REQUIRE(get(430000000, TX_LOW) == TX_NO_CAL);
    fill();
    sector[0x211] = 0x80;
    REQUIRE(get(430000000) == TX_NO_CAL);
    fill();
    range(0x230, 0x0A, 0x36, 0x01, 0x74); /* Not BCD */
    REQUIRE(get(430000000) == TX_NOT_ENABLED);
    fill();
    noisy = true; /* No two reads alike */
    REQUIRE(get(430000000) != TX_ALLOWED);
}

TEST_CASE("Correction of the crystal")
{
    fill();
    REQUIRE(txCal_trim(readFlash) == 0);
    sector[0x21B] = 0xA0;
    sector[0x21C] = 100;
    sector[0x21D] = 0;
    REQUIRE(txCal_trim(readFlash) == 100);
    REQUIRE(txCal_steps(435500000, 100) == 43550100);
    REQUIRE(txCal_steps(435500000, -100) == 43549900);
    REQUIRE(txCal_steps(145500000, 0) == 14550000);
    sector[0x21D] = 0x20; /* Far more than a crystal is off */
    REQUIRE(txCal_trim(readFlash) == 0);
    REQUIRE(get(430000000) == TX_NO_CAL);
}
