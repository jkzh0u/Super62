/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include "core/keyring.h"

namespace
{

/* Write text to a fresh temp file and return its path (freed by the caller). */
char *writeTemp(const char *text)
{
    char tmpl[] = "/tmp/openrtx_keyring_XXXXXX";
    int fd = mkstemp(tmpl);
    REQUIRE(fd >= 0);
    size_t len = std::strlen(text);
    REQUIRE(write(fd, text, len) == (ssize_t)len);
    close(fd);
    return strdup(tmpl);
}

} // namespace

TEST_CASE("Keyring add and look up", "[keyring]")
{
    keyring_clear();
    REQUIRE(keyring_count() == 0);

    uint8_t seed[2] = { 0x34, 0x12 }; /* 0x1234, little-endian */
    REQUIRE(keyring_add(KEYRING_PROTO_NXDN, 5, KEYRING_ALG_NXDN_SCRAMBLER, seed,
                        2));
    REQUIRE(keyring_count() == 1);

    const struct keyringEntry *e = keyring_lookup(KEYRING_PROTO_NXDN, 5);
    REQUIRE(e != nullptr);
    REQUIRE(e->alg == KEYRING_ALG_NXDN_SCRAMBLER);
    REQUIRE(e->key[0] == 0x34);
    REQUIRE(e->key[1] == 0x12);

    /* Unknown key ID: a miss, so the caller passes the call through */
    REQUIRE(keyring_lookup(KEYRING_PROTO_NXDN, 6) == nullptr);
    REQUIRE(keyring_lookup(KEYRING_PROTO_DMR, 5) == nullptr);
}

TEST_CASE("Keyring loads plain text, per protocol and algorithm", "[keyring]")
{
    const char *cfg = "# a comment\n"
                      "\n"
                      "nxdn scrambler 5 0x1234\n"
                      "nxdn scrambler 7 100\n"
                      "dmr bp 1 42\n"
                      "dmr ep 2 0123456789\n";
    REQUIRE(keyring_loadText(cfg) == 4);
    REQUIRE(keyring_count() == 4);

    const struct keyringEntry *e;

    e = keyring_lookup(KEYRING_PROTO_NXDN, 5);
    REQUIRE(e != nullptr);
    REQUIRE(e->alg == KEYRING_ALG_NXDN_SCRAMBLER);
    REQUIRE((e->key[0] | (e->key[1] << 8)) == 0x1234);

    e = keyring_lookup(KEYRING_PROTO_NXDN, 7);
    REQUIRE(e != nullptr);
    REQUIRE((e->key[0] | (e->key[1] << 8)) == 100);

    e = keyring_lookup(KEYRING_PROTO_DMR, 1);
    REQUIRE(e != nullptr);
    REQUIRE(e->alg == KEYRING_ALG_MOTO_BP);
    REQUIRE(e->key[0] == 42);

    e = keyring_lookup(KEYRING_PROTO_DMR, 2);
    REQUIRE(e != nullptr);
    REQUIRE(e->alg == KEYRING_ALG_DMR_EP);
    REQUIRE(e->keyLen == 5);
    /* 0x0123456789, MSB first */
    REQUIRE(e->key[0] == 0x01);
    REQUIRE(e->key[1] == 0x23);
    REQUIRE(e->key[4] == 0x89);
}

TEST_CASE("Keyring loads a Hytera Basic Privacy key", "[keyring]")
{
    const char *cfg = "dmr hbp 0 0123456789\n"
                      "dmr hbp 1 101112131415161718191a1b1c1d1e1f\n"
                      "dmr hbp 2 "
                      "a0a1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebf\n";
    REQUIRE(keyring_loadText(cfg) == 3);

    const struct keyringEntry *e = keyring_lookup(KEYRING_PROTO_DMR, 0);
    REQUIRE(e != nullptr);
    REQUIRE(e->alg == KEYRING_ALG_HYTERA_BP);
    REQUIRE(e->keyLen == 5);
    REQUIRE(e->key[0] == 0x01);
    REQUIRE(e->key[4] == 0x89);

    e = keyring_lookup(KEYRING_PROTO_DMR, 1);
    REQUIRE(e != nullptr);
    REQUIRE(e->keyLen == 16);
    REQUIRE(e->key[15] == 0x1f);

    e = keyring_lookup(KEYRING_PROTO_DMR, 2);
    REQUIRE(e != nullptr);
    REQUIRE(e->keyLen == 32);
    REQUIRE(e->key[31] == 0xbf);

    /* Not 10, 32 or 64 digits, not hex, or not DMR's: rejected */
    REQUIRE(keyring_loadText("dmr hbp 0 01234567\n") == -1);
    REQUIRE(keyring_loadText("dmr hbp 0 012345678z\n") == -1);
    REQUIRE(keyring_loadText("nxdn hbp 0 0123456789\n") == -1);
}

TEST_CASE("Keyring loads a dPMR scrambler key", "[keyring]")
{
    REQUIRE(keyring_loadText("dpmr scrambler 0 1234\n") == 1);
    const struct keyringEntry *e = keyring_lookup(KEYRING_PROTO_DPMR, 0);
    REQUIRE(e != nullptr);
    REQUIRE(e->alg == KEYRING_ALG_NXDN_SCRAMBLER);
    REQUIRE(keyring_lookup(KEYRING_PROTO_NXDN, 0) == nullptr);
    REQUIRE(keyring_loadText("dpmr bp 0 12\n") == -1);
}

TEST_CASE("Keyring loads a TETRA TEA key", "[keyring]")
{
    const char *cfg = "tetra tea1 0 00112233445566778899\n"
                      "tetra tea3 7 ffeeddccbbaa99887766\n";
    REQUIRE(keyring_loadText(cfg) == 2);
    REQUIRE(keyring_count() == 2);

    const struct keyringEntry *e = keyring_lookup(KEYRING_PROTO_TETRA, 0);
    REQUIRE(e != nullptr);
    REQUIRE(e->alg == KEYRING_ALG_TEA1);
    REQUIRE(e->keyLen == 10);
    REQUIRE(e->key[0] == 0x00);
    REQUIRE(e->key[1] == 0x11);
    REQUIRE(e->key[9] == 0x99);

    e = keyring_lookup(KEYRING_PROTO_TETRA, 7);
    REQUIRE(e != nullptr);
    REQUIRE(e->alg == KEYRING_ALG_TEA3);
    REQUIRE(e->key[0] == 0xff);
    REQUIRE(e->key[9] == 0x66);

    /* keyring_at iterates the whole table */
    REQUIRE(keyring_at(0) != nullptr);
    REQUIRE(keyring_at(1) != nullptr);
    REQUIRE(keyring_at(2) == nullptr);
}

TEST_CASE("Keyring loads a TEA1 short key", "[keyring]")
{
    /* short: is TEA1's own already-reduced 32-bit key register */
    const char *cfg = "tetra tea1 0 short:a1b2c3d4\n";
    REQUIRE(keyring_loadText(cfg) == 1);

    const struct keyringEntry *e = keyring_lookup(KEYRING_PROTO_TETRA, 0);
    REQUIRE(e != nullptr);
    REQUIRE(e->alg == KEYRING_ALG_TEA1_SHORT);
    REQUIRE(e->keyLen == 4);
    REQUIRE(e->key[0] == 0xa1);
    REQUIRE(e->key[1] == 0xb2);
    REQUIRE(e->key[2] == 0xc3);
    REQUIRE(e->key[3] == 0xd4);
}

TEST_CASE("Keyring rejects malformed TETRA keys", "[keyring]")
{
    REQUIRE(keyring_loadText("tetra tea1 0 00112233445566778899\n") == 1);

    /* 19 and 21 hex digits, a non-hex digit, wrong proto, TEA on non-TETRA */
    REQUIRE(keyring_loadText("tetra tea1 0 0011223344556677889\n") == -1);
    REQUIRE(keyring_loadText("tetra tea1 0 001122334455667788990\n") == -1);
    REQUIRE(keyring_loadText("tetra tea1 0 0011223344556677889g\n") == -1);
    REQUIRE(keyring_loadText("dmr tea1 0 00112233445566778899\n") == -1);
    REQUIRE(keyring_loadText("tetra scrambler 0 4096\n") == -1);

    /* A short key: 7 and 9 hex digits, a non-hex digit, wrong proto, and
     * TEA2/TEA3 (which do not share TEA1's weakness) do not take one */
    REQUIRE(keyring_loadText("tetra tea1 0 short:a1b2c3d\n") == -1);
    REQUIRE(keyring_loadText("tetra tea1 0 short:a1b2c3d40\n") == -1);
    REQUIRE(keyring_loadText("tetra tea1 0 short:a1b2c3dg\n") == -1);
    REQUIRE(keyring_loadText("dmr tea1 0 short:a1b2c3d4\n") == -1);
    REQUIRE(keyring_loadText("tetra tea2 0 short:a1b2c3d4\n") == -1);
    REQUIRE(keyring_loadText("tetra tea3 0 short:a1b2c3d4\n") == -1);

    /* The good earlier load is still in place */
    REQUIRE(keyring_count() == 1);
    REQUIRE(keyring_lookup(KEYRING_PROTO_TETRA, 0) != nullptr);
}

TEST_CASE("Keyring rejects a malformed list without changing the table",
          "[keyring]")
{
    REQUIRE(keyring_loadText("nxdn scrambler 5 0x1234\n") == 1);

    /* Out-of-range seed, bad algorithm, bad index, trailing junk */
    REQUIRE(keyring_loadText("nxdn scrambler 5 40000\n") == -1);
    REQUIRE(keyring_loadText("nxdn mystery 5 1\n") == -1);
    REQUIRE(keyring_loadText("dmr bp 5 0\n") == -1);
    REQUIRE(keyring_loadText("nxdn scrambler 5 1 extra\n") == -1);

    /* The good earlier load is still in place */
    REQUIRE(keyring_count() == 1);
    REQUIRE(keyring_lookup(KEYRING_PROTO_NXDN, 5) != nullptr);
}

TEST_CASE("Keyring hot reload picks up a changed file", "[keyring]")
{
    char *path = writeTemp("nxdn scrambler 5 0x1111\ndmr bp 1 10\n");
    keyring_setSource(path);

    REQUIRE(keyring_reload() == 2);
    const struct keyringEntry *e = keyring_lookup(KEYRING_PROTO_NXDN, 5);
    REQUIRE(e != nullptr);
    REQUIRE((e->key[0] | (e->key[1] << 8)) == 0x1111);
    REQUIRE(keyring_lookup(KEYRING_PROTO_DMR, 1) != nullptr);

    /* Rewrite the same file with a different list, then reload in place */
    FILE *f = std::fopen(path, "wb");
    REQUIRE(f != nullptr);
    std::fputs("nxdn scrambler 9 0x2222\n", f);
    std::fclose(f);

    REQUIRE(keyring_reload() == 1);
    REQUIRE(keyring_lookup(KEYRING_PROTO_NXDN, 5) == nullptr); /* gone */
    e = keyring_lookup(KEYRING_PROTO_NXDN, 9);
    REQUIRE(e != nullptr);
    REQUIRE((e->key[0] | (e->key[1] << 8)) == 0x2222);

    keyring_setSource(nullptr);
    std::remove(path);
    std::free(path);
}
