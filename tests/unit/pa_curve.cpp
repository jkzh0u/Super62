/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* The C62's transmit power curves (drivers/baseband/pa_curve_c62.h) */

#include <catch2/catch_test_macros.hpp>
#include "drivers/baseband/pa_curve_c62.h"

TEST_CASE("Drive for a transmit power, each band")
{
    for (bool vhf : { false, true }) {
        const struct paPoint *p = vhf ? PA_CURVE_VHF : PA_CURVE_UHF;
        for (size_t i = 0; i < PA_CURVE_POINTS; i++)
            REQUIRE(paCurve_permille(vhf, p[i].mW) == p[i].permille);
        uint32_t last = 0;
        for (uint32_t mW = 0; mW <= 20000; mW += 50) {
            uint32_t duty = paCurve_permille(vhf, mW);
            REQUIRE(duty >= last);
            /* Never more than the 60 % it always had */
            REQUIRE(duty <= 600);
            last = duty;
        }
    }
    /* 26 % made 5 W on 145 MHz: no more than that */
    REQUIRE(paCurve_permille(true, 5000) <= 260);
}
