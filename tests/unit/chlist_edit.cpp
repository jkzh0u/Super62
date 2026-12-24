/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The channel list editor (core/chlist_edit.h): taking a list built by
 * scripts/chlist.py in and writing it out again gives the same bytes, and
 * edited lists (channels added, deleted, moved, zones and keys changed) read
 * back as edited.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "core/chlist.h"
#include "core/chlist_edit.h"

static std::vector<uint8_t> load(const char *path)
{
    std::vector<uint8_t> image;
    FILE *f = std::fopen(path, "rb");
    REQUIRE(f != nullptr);
    int c;
    while ((c = std::fgetc(f)) != EOF)
        image.push_back((uint8_t)c);
    std::fclose(f);
    return image;
}

static int collect(void *ctx, const void *data, size_t len)
{
    auto *v = static_cast<std::vector<uint8_t> *>(ctx);
    const uint8_t *p = static_cast<const uint8_t *>(data);
    v->insert(v->end(), p, p + len);
    return 0;
}

static std::vector<uint8_t> written()
{
    std::vector<uint8_t> out;
    int n = che_write(collect, &out);
    REQUIRE(n == (int)out.size());
    REQUIRE(che_write(nullptr, nullptr) == n);
    return out;
}

/* The editor on the list just opened */
static void start(const std::vector<uint8_t> &image)
{
    /* The list the editor held is gone with its image: open the new one
     * before the editor reads anything */
    REQUIRE(chlist_open(image.data(), image.size()) == 0);
    che_discard();
    REQUIRE(che_isOpen());
    REQUIRE_FALSE(che_dirty());
}

static void roundTrip(const char *path)
{
    std::vector<uint8_t> image = load(path);
    start(image);
    std::vector<uint8_t> out = written();
    REQUIRE(out.size() == image.size());
    REQUIRE(out == image);
}

TEST_CASE("Channel list editor: the example list comes out as it went in",
          "[chlist][chedit]")
{
    roundTrip(CHE_EXAMPLE_IMAGE);
}

TEST_CASE("Channel list editor: the TTC TETRA list comes out as it went in",
          "[chlist][chedit]")
{
    roundTrip(CHE_TTC_IMAGE);
}

TEST_CASE("Channel list editor: keys and zones come out as they went in",
          "[chlist][chedit]")
{
    roundTrip(CHE_KEYS_IMAGE);
}

TEST_CASE("Channel list editor: the test lists come out as they went in",
          "[chlist][chedit]")
{
    roundTrip(CHE_IDS_IMAGE);
    roundTrip(CHE_CPS_IMAGE);
}

TEST_CASE("Channel list editor: the GMRS example list comes out as it went in",
          "[chlist][chedit]")
{
    roundTrip(CHE_GMRS_IMAGE);
}

TEST_CASE("Channel list editor: edits read back", "[chlist][chedit]")
{
    std::vector<uint8_t> image = load(CHE_KEYS_IMAGE);
    start(image);
    size_t n = che_count();
    REQUIRE(n == 9);

    /* Rename, retune, move a zone's channel */
    REQUIRE(che_setName(0, "Home 2") == 0);
    che_edit(0)->rxHz = 462712500;
    REQUIRE(che_dirty());

    /* Delete channel 1 (Fire Dispatch, a BP key): later ones shift down,
     * a key of the channel goes with it */
    size_t keysBefore = chlist_keyCount();
    REQUIRE(che_delete(1) == 0);
    REQUIRE(che_count() == n - 1);

    /* Insert a new channel at the front: the rest shift up */
    struct cheChannel c = *che_get(0);
    c.zones[0] = c.zones[1] = 0;
    REQUIRE(che_insert(0, &c) == 0);
    REQUIRE(che_setName(0, "Front") == 0);
    REQUIRE(che_move(0, 1) == 1);

    std::vector<uint8_t> out = written();
    REQUIRE(out.size() < image.size() + 400);
    REQUIRE(chlist_open(out.data(), out.size()) == 0);
    REQUIRE(chlist_channelCount() == n);
    struct chlistChannel ch;
    REQUIRE(chlist_channel(0, &ch));
    REQUIRE(std::string(ch.name) == "Home 2");
    REQUIRE(ch.rxHz == 462712500);
    REQUIRE(chlist_channel(1, &ch));
    REQUIRE(std::string(ch.name) == "Front");
    REQUIRE(chlist_channel(2, &ch));
    REQUIRE(std::string(ch.name) == "GO CN Tower");

    /* The zones follow their channels: GO has its two NXDN channels and
     * GO Simplex, OnQ one */
    REQUIRE(chlist_zoneCount() == 2);
    REQUIRE(std::string(chlist_zoneName(0)) == "GO");
    REQUIRE(chlist_zoneSize(0) == 3);
    REQUIRE(chlist_zoneChannel(0, 0) == 2);
    REQUIRE(std::string(chlist_zoneName(1)) == "OnQ");

    /* The key of the deleted channel is gone; the BP key for every
     * channel and the others stay, on the channels they were for */
    REQUIRE(chlist_keyCount() == keysBefore - 1);
    uint8_t alg, key[32];
    REQUIRE(chlist_key(2, 1 /* NXDN */, 1, &alg, key));
    REQUIRE(key[0] == (777 & 255));
    REQUIRE(chlist_key(3, 1, 1, &alg, key));
    REQUIRE(key[0] == (4321 & 255));
}

TEST_CASE("Channel list editor: keys and zones can be set", "[chlist][chedit]")
{
    std::vector<uint8_t> image = load(CHE_EXAMPLE_IMAGE);
    start(image);
    REQUIRE(che_zoneCount() == 0);

    int z = che_zoneAdd("Mine");
    REQUIRE(z == 0);
    REQUIRE(che_zoneAdd("Empty") == 1);
    REQUIRE(che_setZone(2, 0, true) == 0);
    REQUIRE(che_setZone(3, 0, true) == 0);

    struct cheKey k;
    memset(&k, 0, sizeof(k));
    k.proto = 3; /* TETRA */
    k.alg = 4;   /* TEA1 */
    k.keyLen = 10;
    for (int i = 0; i < 10; i++)
        k.key[i] = (uint8_t)(0x10 + i);
    REQUIRE(che_setKey(2, &k) == 0);

    struct cheKey dmr;
    memset(&dmr, 0, sizeof(dmr));
    dmr.proto = 0;
    dmr.alg = CHE_ALG_DMR_EP;
    dmr.keyId = 1;
    dmr.keyLen = 5;
    dmr.key[4] = 0x42;
    REQUIRE(che_setKey(4, &dmr) == 0);

    std::vector<uint8_t> out = written();
    REQUIRE(chlist_open(out.data(), out.size()) == 0);
    REQUIRE(chlist_zoneCount() == 1); /* the empty zone is not kept */
    REQUIRE(chlist_zoneSize(0) == 2);
    REQUIRE(std::string(chlist_zoneName(0)) == "Mine");
    uint8_t alg, kid, key[32];
    REQUIRE(chlist_channelKey(2, 3, &alg, &kid, key));
    REQUIRE(alg == 4);
    REQUIRE(key[9] == 0x19);
    uint8_t ep[5];
    REQUIRE(chlist_dmrKey(4, ep, &kid));
    REQUIRE(ep[4] == 0x42);

    /* Back in the editor the same */
    che_discard();
    struct cheKey got;
    REQUIRE(che_key(2, 3, &got));
    REQUIRE(got.keyLen == 10);
    REQUIRE(che_key(4, 0, &got));
    REQUIRE(got.alg == CHE_ALG_DMR_EP);
    che_clearKey(4, 0);
    REQUIRE_FALSE(che_key(4, 0, &got));
}

TEST_CASE("Channel list editor: a channel can be in several zones",
          "[chlist][chedit]")
{
    std::vector<uint8_t> image = load(CHE_EXAMPLE_IMAGE);
    start(image);
    size_t n = che_count();
    REQUIRE(n >= 6);

    REQUIRE(che_zoneAdd("A") == 0);
    REQUIRE(che_zoneAdd("B") == 1);
    REQUIRE(che_zoneAdd("C") == 2);
    /* Set in no order: the image has each zone's channels ascending */
    REQUIRE(che_setZone(4, 0, true) == 0);
    REQUIRE(che_setZone(1, 0, true) == 0);
    REQUIRE(che_setZone(4, 1, true) == 0);
    REQUIRE(che_setZone(2, 2, true) == 0);
    REQUIRE(che_setZone(4, 2, true) == 0);
    REQUIRE(che_zonesOf(4) == 3);
    REQUIRE(che_zoneSize(0) == 2);
    REQUIRE(che_inZone(4, 1));
    REQUIRE_FALSE(che_inZone(1, 1));
    REQUIRE(che_setZone(1, 7, true) < 0);

    std::vector<uint8_t> out = written();
    REQUIRE(chlist_open(out.data(), out.size()) == 0);
    REQUIRE(chlist_zoneCount() == 3);
    REQUIRE(chlist_zoneSize(0) == 2);
    REQUIRE(chlist_zoneChannel(0, 0) == 1);
    REQUIRE(chlist_zoneChannel(0, 1) == 4);
    REQUIRE(chlist_zoneSize(1) == 1);
    REQUIRE(chlist_zoneChannel(1, 0) == 4);
    REQUIRE(chlist_zoneSize(2) == 2);
    REQUIRE(chlist_zoneChannel(2, 0) == 2);
    REQUIRE(chlist_zoneChannel(2, 1) == 4);

    /* Reading it into the editor keeps all of the memberships, and writes
     * the same bytes again */
    che_discard();
    REQUIRE(che_zonesOf(4) == 3);
    REQUIRE(written() == out);

    /* Deleting a zone: the zones above it move down, the channels stay */
    REQUIRE(che_zoneDelete(0) == 0);
    REQUIRE(che_zoneCount() == 2);
    REQUIRE(std::string(che_zoneName(0)) == "B");
    REQUIRE(che_zoneSize(0) == 1);       /* was B */
    REQUIRE(che_zoneSize(1) == 2);       /* was C */
    REQUIRE(che_inZone(4, 0));
    REQUIRE(che_inZone(4, 1));
    REQUIRE_FALSE(che_inZone(1, 0));
    REQUIRE(che_count() == n);
    che_discard();
    REQUIRE(che_zoneCount() == 3);

    /* Out of one zone: the others stay */
    REQUIRE(che_setZone(4, 1, false) == 0);
    REQUIRE(che_zonesOf(4) == 2);
    REQUIRE(che_zoneSize(1) == 0);

    /* Moving channels keeps their zones, whichever two are swapped */
    REQUIRE(che_swap(4, 1) == 0);
    REQUIRE(che_inZone(1, 0));
    REQUIRE(che_inZone(1, 2));
    REQUIRE(che_inZone(4, 0));
    REQUIRE_FALSE(che_inZone(4, 2));
    REQUIRE(che_move(1, 1) == 2);
    REQUIRE(che_inZone(2, 2));
    REQUIRE(che_inZone(2, 0));
    REQUIRE(che_inZone(1, 2));
    REQUIRE_FALSE(che_inZone(1, 0));
    REQUIRE(che_swap(0, n) < 0);

    /* Deleting a channel takes its entries away and renumbers the rest */
    size_t before = che_zoneSize(0);
    REQUIRE(che_delete(2) == 0);
    REQUIRE(che_zoneSize(0) == before - 1);
    out = written();
    REQUIRE(chlist_open(out.data(), out.size()) == 0);
    REQUIRE(chlist_channelCount() == n - 1);
    for (size_t z = 0; z < chlist_zoneCount(); z++)
        for (size_t k = 0; k < chlist_zoneSize(z); k++)
            REQUIRE(chlist_zoneChannel(z, k) < (int)(n - 1));
}

TEST_CASE("Channel list editor: an empty list can be filled",
          "[chlist][chedit]")
{
    chlist_close();
    che_discard();
    REQUIRE(che_open() == 0);
    REQUIRE(che_count() == 0);
    struct cheChannel c;
    memset(&c, 0, sizeof(c));
    c.rxHz = c.txHz = 146520000;
    c.name = "Calling";
    c.mode = 1;
    c.bandwidth = 1;
    REQUIRE(che_insert(0, &c) == 0);
    std::vector<uint8_t> out = written();
    REQUIRE(chlist_open(out.data(), out.size()) == 0);
    REQUIRE(chlist_channelCount() == 1);
}

TEST_CASE("Channel list editor: NAC and the size limit", "[chlist][chedit]")
{
    std::vector<uint8_t> image = load(CHE_EXAMPLE_IMAGE);
    start(image);
    struct cheChannel *c = che_edit(0);
    che_setNac(c, 0x293);
    REQUIRE(che_nac(c) == 0x293);
    che_setNac(c, -1);
    REQUIRE(che_nac(c) == -1);

    /* Fill the editor: it says no, and the image stays a valid size */
    struct cheChannel like = *che_get(0);
    int r = 0;
    while (r >= 0)
        r = che_insert(0, &like);
    REQUIRE(che_count() <= CHE_MAX_CHANNELS);
}

TEST_CASE("Channel list editor: contacts come out as they went in",
          "[chlist][chedit][contacts]")
{
    std::vector<uint8_t> image = load(CHE_CONTACTS_A_IMAGE);
    start(image);

    /* DMR 8, 9, 91, 3020, then NXDN 100 and P25 500 (type bits above) */
    REQUIRE(che_contactCount() == 6);
    uint32_t key;
    const char *name;
    REQUIRE(che_contact(0, &key, &name));
    REQUIRE(key == 8);
    REQUIRE(std::string(name) == "Ontario");
    REQUIRE(che_contactIsDmr(key));
    REQUIRE(che_contact(4, &key, &name));
    REQUIRE(key == (CHLIST_NXDN_NAME | 100));
    REQUIRE_FALSE(che_contactIsDmr(key));
    REQUIRE(che_contact(5, &key, &name));
    REQUIRE((key & CHLIST_P25_NAME) != 0);
    REQUIRE_FALSE(che_contact(6, &key, &name));
    REQUIRE_FALSE(che_dirty());
    REQUIRE(written() == image);
}

TEST_CASE("Channel list editor: contacts can be added, renamed and deleted",
          "[chlist][chedit][contacts]")
{
    std::vector<uint8_t> image = load(CHE_CONTACTS_A_IMAGE);
    std::vector<uint8_t> expected = load(CHE_CONTACTS_B_IMAGE);
    start(image);

    /* 91 renamed; 3020 given the ID 3021 (it moves after 91 either way);
     * 9 deleted; 31337 added; the NXDN name renamed */
    int i = che_contactFind(91);
    REQUIRE(i >= 0);
    REQUIRE(che_contactSetName((size_t)i, "World") == 0);
    REQUIRE(che_dirty());

    i = che_contactFind(3020);
    REQUIRE(i >= 0);
    int moved = che_contactSetId((size_t)i, 3021);
    REQUIRE(moved >= 0);
    uint32_t key;
    const char *name;
    REQUIRE(che_contact((size_t)moved, &key, &name));
    REQUIRE(key == 3021);
    REQUIRE(std::string(name) == "Ontario");

    i = che_contactFind(9);
    REQUIRE(i >= 0);
    REQUIRE(che_contactDelete((size_t)i) == 0);
    REQUIRE(che_contactFind(9) < 0);

    int added = che_contactInsert(31337, "New one");
    REQUIRE(added >= 0);
    REQUIRE(che_contact((size_t)added, &key, &name));
    REQUIRE(key == 31337);

    i = che_contactFind(CHLIST_NXDN_NAME | 100);
    REQUIRE(i >= 0);
    REQUIRE(che_contactSetName((size_t)i, "Yard 2") == 0);

    REQUIRE(che_contactCount() == 6);

    /* The list python builds for the edited contacts, byte for byte */
    std::vector<uint8_t> out = written();
    REQUIRE(out == expected);

    /* And it reads back */
    REQUIRE(chlist_open(out.data(), out.size()) == 0);
    REQUIRE(chlist_dmrCount() == 6);
    REQUIRE(std::string(chlist_dmrName(91)) == "World");
    REQUIRE(std::string(chlist_dmrName(3021)) == "Ontario");
    REQUIRE(chlist_dmrName(3020) == nullptr);
    REQUIRE(chlist_dmrName(9) == nullptr);
    REQUIRE(std::string(chlist_dmrName(31337)) == "New one");
    REQUIRE(std::string(chlist_nxdnName(100)) == "Yard 2");
    const char *tg = nullptr;
    REQUIRE(chlist_p25Talkgroup(500, &tg, nullptr, nullptr, nullptr));
    REQUIRE(std::string(tg) == "Fire");
    REQUIRE(chlist_channelCount() == 1);

    /* Discarding gives the list in use again (the one just written) */
    che_discard();
    REQUIRE(che_contactCount() == 6);
    REQUIRE(che_contactFind(31337) >= 0);
    REQUIRE_FALSE(che_dirty());
    start(image);
    REQUIRE(che_contactFind(31337) < 0);
}

TEST_CASE("Channel list editor: contact limits", "[chlist][chedit][contacts]")
{
    std::vector<uint8_t> image = load(CHE_CONTACTS_A_IMAGE);
    start(image);

    /* IDs: 1 to 16777215, not listed twice */
    REQUIRE(che_contactInsert(0, "Zero") == -3);
    REQUIRE(che_contactInsert(CHE_DMR_ID_MAX + 1, "Big") == -3);
    REQUIRE(che_contactInsert(91, "Again") == -3);
    REQUIRE(che_contactInsert(CHE_DMR_ID_MAX, "Last") >= 0);
    REQUIRE(che_contactSetId((size_t)che_contactFind(91), 3020) == -3);
    REQUIRE(che_contactSetId((size_t)che_contactFind(91), 0) == -3);
    REQUIRE(che_contactSetId(99, 5) == -1);
    REQUIRE(che_contactSetName(99, "x") == -1);
    REQUIRE(che_contactDelete(99) == -1);

    /* NXDN and P25 names are renamed only */
    size_t nx = (size_t)che_contactFind(CHLIST_NXDN_NAME | 100);
    REQUIRE(che_contactSetId(nx, 5) == -2);
    REQUIRE(che_contactDelete(nx) == -2);
    REQUIRE(che_contactSetName(nx, "Renamed") == 0);

    /* Long names are cut to the limit */
    std::string longName(80, 'x');
    int i = che_contactInsert(777, longName.c_str());
    REQUIRE(i >= 0);
    const char *name;
    REQUIRE(che_contact((size_t)i, nullptr, &name));
    REQUIRE(strlen(name) == CHE_CONTACT_NAME_MAX);

    /* The same name twice is kept once in the image */
    REQUIRE(che_contactInsert(778, longName.c_str()) >= 0);
    std::vector<uint8_t> out = written();
    REQUIRE(chlist_open(out.data(), out.size()) == 0);
    REQUIRE(std::string(chlist_dmrName(777)) == std::string(chlist_dmrName(778)));
    REQUIRE(chlist_dmrName(777) == chlist_dmrName(778));

    /* Fill the editor: it says no, and the image stays a valid size */
    che_discard();
    int r = 0;
    uint32_t id = 100000;
    while (r >= 0)
        r = che_contactInsert(id++, "Filler");
    REQUIRE(r == -1);
    REQUIRE(che_contactCount() == CHE_MAX_CONTACTS);
    out = written();
    REQUIRE(chlist_open(out.data(), out.size()) == 0);
    REQUIRE(chlist_dmrCount() == CHE_MAX_CONTACTS);
}

TEST_CASE("Channel list editor: contacts with channels, zones and keys",
          "[chlist][chedit][contacts]")
{
    std::vector<uint8_t> image = load(CHE_KEYS_IMAGE);
    start(image);
    size_t channels = che_count();
    size_t zones = che_zoneCount();
    size_t keys = chlist_keyCount();

    REQUIRE(che_contactInsert(4242, "Added") >= 0);
    std::vector<uint8_t> out = written();
    REQUIRE(chlist_open(out.data(), out.size()) == 0);
    REQUIRE(chlist_channelCount() == channels);
    REQUIRE(chlist_zoneCount() == zones);
    REQUIRE(chlist_keyCount() == keys);
    REQUIRE(std::string(chlist_dmrName(4242)) == "Added");
    REQUIRE(std::string(chlist_nxdnName(100)) == "Yard");

    /* Deleting every contact of a list without keys leaves a plain image */
    std::vector<uint8_t> plain = load(CHE_CONTACTS_A_IMAGE);
    start(plain);
    for (int i = (int)che_contactCount() - 1; i >= 0; i--) {
        uint32_t key;
        che_contact((size_t)i, &key, nullptr);
        if (che_contactIsDmr(key))
            REQUIRE(che_contactDelete((size_t)i) == 0);
    }
    out = written();
    REQUIRE(chlist_open(out.data(), out.size()) == 0);
    REQUIRE(chlist_dmrCount() == 2);
}

TEST_CASE("Channel list editor: TETRA names, talkgroups and radios apart",
          "[chlist][chedit][contacts]")
{
    std::vector<uint8_t> image = load(CHE_TETRA_A_IMAGE);
    std::vector<uint8_t> expected = load(CHE_TETRA_B_IMAGE);
    start(image);
    REQUIRE(written() == image);

    /* The priority is not disturbed by the kind */
    struct chlistId d;
    REQUIRE(chlist_id(1, &d));
    REQUIRE(d.priority == 15);
    REQUIRE_FALSE(d.issi);
    REQUIRE(chlist_id(2, &d));
    REQUIRE(d.priority == 0);
    REQUIRE(d.issi);

    /* Not among the DMR, NXDN and P25 ones */
    REQUIRE(che_contactCount() == 1);
    REQUIRE(che_contactKindCount(CHE_CT_DMR) == 1);
    REQUIRE(che_contactKindCount(CHE_CT_GSSI) == 4);
    REQUIRE(che_contactKindCount(CHE_CT_ISSI) == 1);
    REQUIRE(che_contactKindCount(CHE_CT_NXDN) == 0);

    int radio = che_contactKindAt(CHE_CT_ISSI, 0);
    uint32_t key;
    const char *name;
    REQUIRE(radio == CHE_TETRA_AT + 2);
    REQUIRE(che_contact((size_t)radio, &key, &name));
    REQUIRE(key == (CHE_KEY_TETRA | 5398));
    REQUIRE(std::string(name) == "Dispatch");
    REQUIRE_FALSE(che_contactIsDmr(key));
    REQUIRE(che_contactKindAt(CHE_CT_ISSI, 1) < 0);
    REQUIRE(che_contactKindAt(CHE_CT_GSSI, 2) == CHE_TETRA_AT + 3);
    REQUIRE(che_contactKindPos(CHE_TETRA_AT + 3) == 2);
    REQUIRE(che_contactKind(CHE_TETRA_AT + 5) == -1);

    /* Bad and listed SSIs */
    REQUIRE(che_tetraInsert(0, false, "x") == -3);
    REQUIRE(che_tetraInsert(0x1000000, false, "x") == -3);
    REQUIRE(che_tetraInsert(5398, false, "x") == -3);
    REQUIRE(che_contactSetId(CHE_TETRA_AT + 1, 5398) == -3);
    REQUIRE(che_contactSetId(CHE_TETRA_AT + 1, 0) == -3);
    REQUIRE(che_tetraSetIssi(0, true) == -1);
    REQUIRE_FALSE(che_dirty());

    /* Renamed, another SSI, deleted, made a radio, two added */
    REQUIRE(che_contactSetName(CHE_TETRA_AT + 1, "Bus One") == 0);
    REQUIRE(che_contactSetId(CHE_TETRA_AT + 1, 111) == CHE_TETRA_AT + 1);
    REQUIRE(che_contactDelete(CHE_TETRA_AT + 3) == 0);
    REQUIRE(che_tetraSetIssi(CHE_TETRA_AT + 3, true) == 0);
    REQUIRE(che_tetraInsert(1, false, "New group") == CHE_TETRA_AT + 4);
    REQUIRE(che_tetraInsert(2, true, "New radio") == CHE_TETRA_AT + 5);
    REQUIRE(che_dirty());

    /* As python builds it, byte for byte: filters and priority kept */
    REQUIRE(written() == expected);

    che_discard();
    REQUIRE(che_contactKindCount(CHE_CT_GSSI) == 4);

    /* Full: no more, and the image reads back */
    int r = 0;
    for (uint32_t ssi = 100000; r >= 0; ssi++)
        r = che_tetraInsert(ssi, false, "Filler");
    REQUIRE(r == -1);
    std::vector<uint8_t> out = written();
    REQUIRE(chlist_open(out.data(), out.size()) == 0);
    REQUIRE(chlist_idCount() == CHE_MAX_TETRA);
}
