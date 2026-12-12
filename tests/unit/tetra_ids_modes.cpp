/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include "protocols/TETRA/TetraIds.h"

TEST_CASE("A filter no TETRA identity is in lets every TETRA call through",
          "[tetra][ids]")
{
    // "Rail" holds only TF_EVERY's alarm: no TETRA identity of its own
    REQUIRE(tetraIds_filterApplies(1));
    REQUIRE_FALSE(tetraIds_filterApplies(2));
    REQUIRE(tetraIds_filterApplies(3));
    REQUIRE_FALSE(tetraIds_filterApplies(0));

    REQUIRE(tetraIds_inFilter(100010, 2));
    REQUIRE(tetraIds_inFilter(9001, 2));
    REQUIRE_FALSE(tetraIds_inFilter(100010, 3));
}

TEST_CASE("Stepping passes over the filters that don't apply in T mode",
          "[tetra][ids]")
{
    tetraIds_selectFilter(1);
    REQUIRE(tetraIds_selectedFilter() == 1);
    tetraIds_stepFilter(1);
    REQUIRE(tetraIds_selectedFilter() == 3);
    tetraIds_stepFilter(-1);
    REQUIRE(tetraIds_selectedFilter() == 1);
    tetraIds_stepFilter(-1);
    REQUIRE(tetraIds_selectedFilter() == 0);
    tetraIds_stepFilter(-1);
    REQUIRE(tetraIds_selectedFilter() == 3);

    // Selected directly (N and P mode), and held then released
    tetraIds_selectFilter(2);
    REQUIRE(tetraIds_selectedFilter() == 2);
    tetraIds_hold(101011);
    tetraIds_selectFilter(9);
    REQUIRE(tetraIds_held() == 101011);
    tetraIds_selectFilter(0);
    REQUIRE(tetraIds_held() == 0);
    REQUIRE(tetraIds_selectedFilter() == 0);
}
