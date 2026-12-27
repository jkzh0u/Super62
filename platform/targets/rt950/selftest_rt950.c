/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include "interfaces/selftest.h"
#include "core/state.h"
#include "drivers/baseband/BK4819.h"
#include "drivers/baseband/SI4732.h"
#include "hwconfig.h"
#include "rt950_flash.h"

extern const struct SI4732 rt950_si4732;

static struct selftestItem *add(struct selftestItem *items, size_t max,
                                size_t *n, const char *name, bool ok)
{
    static struct selftestItem spare;
    struct selftestItem *it = (*n < max) ? &items[(*n)++] : &spare;
    snprintf(it->name, sizeof(it->name), "%s", name);
    it->result = ok ? SELFTEST_PASS : SELFTEST_FAIL;
    return it;
}

/** Registers that are set at the start read back as they were set */
static bool answers(const struct BK4819 *dev)
{
    return BK4819_readReg(dev, 0x3e) == 0x94c6
        && BK4819_readReg(dev, 0x1d) == 0xe555;
}

size_t selftest_run(struct selftestItem *items, size_t max)
{
    size_t n = 0;
    struct selftestItem *it;

    bool ok = answers(&rt950_vhf);
    it = add(items, max, &n, "VHF chip", ok);
    snprintf(it->value, sizeof(it->value), ok ? "answers" : "no answer");
    ok = answers(&rt950_uhf);
    it = add(items, max, &n, "UHF chip", ok);
    snprintf(it->value, sizeof(it->value), ok ? "answers" : "no answer");

    const uint8_t part = SI4732_part(&rt950_si4732);
    it = add(items, max, &n, "Broadcast", part == 32);
    if (part != 0)
        snprintf(it->value, sizeof(it->value), "SI47%u", part);
    else
        snprintf(it->value, sizeof(it->value), "no answer");

    const uint32_t id = rt950Flash_id();
    it = add(items, max, &n, "Flash", id != 0 && id != 0xffffff);
    snprintf(it->value, sizeof(it->value), "ID %06lx", (unsigned long)id);

    it = add(items, max, &n, "GPS", rt950_gpsHeard() != 0);
    if (rt950_gpsHeard() != 0) {
        snprintf(it->value, sizeof(it->value), "talks");
    } else {
        snprintf(it->value, sizeof(it->value), "%s",
                 state.settings.gps_enabled ? "nothing heard" : "off");
        if (!state.settings.gps_enabled)
            it->result = SELFTEST_INFO;
    }

    const uint16_t mv = state.v_bat;
    it = add(items, max, &n, "Battery", mv >= 6000 && mv <= 8600);
    snprintf(it->value, sizeof(it->value), "%u.%02u V", mv / 1000,
             mv % 1000 / 10);
    return n;
}

/* Those of the VHF chip, then of the UHF chip: the addresses go round */
bool selftest_reg(uint16_t n, uint8_t *addr, uint16_t *value)
{
    if (n >= 256)
        return false;
    *addr = (uint8_t)(n & 0x7f);
    if (value != NULL)
        *value = BK4819_readReg(n < 128 ? &rt950_vhf : &rt950_uhf, *addr);
    return true;
}
