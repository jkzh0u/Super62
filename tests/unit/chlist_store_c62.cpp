/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include "core/chlist_edit.h"
extern "C" {
#include "drivers/NVM/chlist_store_c62.h"
}
#include "drivers/NVM/flash_guard_c62.h"

#define NEW_AT 0x320000
#define OLD_AT 0x380000
#define LIST_AT 0x2c0000

extern "C" {
uint8_t fakeFlash[0x400000];
static const char *image = "";
static unsigned outside; /* Erases and writes out of the partition */

int flash_read(const struct device *, long off, void *data, size_t len)
{
    memcpy(data, fakeFlash + off, len);
    return 0;
}

static void count(long off, size_t len)
{
    if (off < NEW_AT || off + len > NEW_AT + 0x20000)
        outside++;
}

int flash_write(const struct device *, long off, const void *data, size_t len)
{
    count(off, len);
    for (size_t i = 0; i < len; i++)
        fakeFlash[off + i] &= ((const uint8_t *)data)[i];
    return 0;
}

int flash_erase(const struct device *, long off, size_t len)
{
    count(off, len);
    memset(fakeFlash + off, 0xff, len);
    return 0;
}

int che_write(cheSink sink, void *ctx)
{
    int len = (int)strlen(image);
    if (sink != NULL && sink(ctx, image, len) != 0)
        return -2;
    return len;
}

void sys_arch_reboot(int)
{
}
}

/** What the radio would open after a restart, "" for the flashed list */
static const char *boot(void)
{
    static char got[64];
    const void *p;
    size_t len;

    got[0] = '\0';
    if (chlistStore_find(&p, &len) == 0) {
        memcpy(got, p, len);
        got[len] = '\0';
    }
    return got;
}

static void save(const char *what)
{
    image = what;
    REQUIRE(che_save() == 0);
}

/* A radio edited by an older firmware: a saved bank, moved to the old place */
static void oldEdits(void)
{
    memset(fakeFlash, 0xff, sizeof(fakeFlash));
    boot();
    save("old edits");
    memcpy(fakeFlash + OLD_AT, fakeFlash + NEW_AT, 0x20000);
    memset(fakeFlash + NEW_AT, 0xff, 0x20000);
    outside = 0;
}

TEST_CASE("old edits are read, the next save goes to the new place")
{
    oldEdits();
    REQUIRE(strcmp(boot(), "old edits") == 0);
    save("new edits");
    REQUIRE(strcmp(boot(), "new edits") == 0);
    save("newer edits");
    REQUIRE(strcmp(boot(), "newer edits") == 0);
    REQUIRE(outside == 0);
}

TEST_CASE("restoring the flashed list does not bring old edits back")
{
    bool saved = false;

    SECTION("straight from the old place")
    {
    }
    SECTION("after saves in the new place")
    {
        saved = true;
    }

    oldEdits();
    boot();
    if (saved) {
        save("one");
        boot();
        save("two");
        boot();
    }
    REQUIRE(che_restore() == 0);
    REQUIRE(strcmp(boot(), "") == 0);
    REQUIRE_FALSE(che_isEdited());
    REQUIRE(che_restore() == 0);
    REQUIRE(strcmp(boot(), "") == 0);
    save("after");
    REQUIRE(strcmp(boot(), "after") == 0);
    REQUIRE(outside == 0);
}

TEST_CASE("other data in either place is not a list")
{
    for (size_t i = 0; i < sizeof(fakeFlash); i++)
        fakeFlash[i] = (uint8_t)(i * 7 + (i >> 8));
    REQUIRE(strcmp(boot(), "") == 0);
}

TEST_CASE("old edits of another flashed list are not used")
{
    oldEdits();
    fakeFlash[LIST_AT] = 0;
    REQUIRE(strcmp(boot(), "") == 0);
}

TEST_CASE("nothing from 0x350000 on may be written")
{
    REQUIRE(c62Flash_writable(0x2b0000, 0x1000));
    REQUIRE(c62Flash_writable(0x34f000, 0x1000));
    REQUIRE_FALSE(c62Flash_writable(0x34f000, 0x1001));
    REQUIRE_FALSE(c62Flash_writable(0x350000, 1));
    REQUIRE_FALSE(c62Flash_writable(0x3b0000, 0x1000));
    REQUIRE_FALSE(c62Flash_writable(0x2aff00, 0x100));
    REQUIRE_FALSE(c62Flash_writable(0x300000, SIZE_MAX));
}
