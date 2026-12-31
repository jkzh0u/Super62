/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include "protocols/TETRA/TetraIds.h"
#include "chlist_load.h"

TEST_CASE("TETRA network names", "[tetra][ids]")
{
    REQUIRE(std::strcmp(tetraIds_mncName(302, 2013), "Transit TETRA") == 0);
    REQUIRE(std::strcmp(tetraIds_mncName(302, 1), "Other TETRA") == 0);

    // Not listed, or the wrong country
    REQUIRE(tetraIds_mncName(302, 2) == nullptr);
    REQUIRE(tetraIds_mncName(1, 2013) == nullptr);
}
