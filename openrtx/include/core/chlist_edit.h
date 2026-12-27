/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_CHLIST_EDIT_H
#define OPENRTX_CHLIST_EDIT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/chlist.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Front panel programming (CONFIG_CHLIST_EDIT): the channel list edited on
 * the radio. The editor takes the list in use (core/chlist.h) into a model
 * of its own: the channels, their zones, scan lists and privacy keys, and the contacts
 * (the DMR, NXDN and P25 names, and the TETRA ones). What it does not edit
 * (the TETRA filters, ranges and location areas, the NXDN and P25 talkgroup
 * filters) is carried over from the list in use. Saving writes a whole new image, in the format chlist.h describes and
 * scripts/chlist.py writes (the same bytes for the same list), which the
 * platform keeps apart from the flashed one (platform/drivers/NVM/
 * chlist_store_c62.h) and opens instead at the next start.
 *
 * The list in use is read in place all the time (names point into it), so
 * a save never replaces it under the running firmware: the radio restarts
 * once the edited list is stored.
 */

/** Channels the editor holds (the list's own limit is its 64 kB image) */
#define CHE_MAX_CHANNELS 512
/** Privacy keys (KEY entries) and DMR Enhanced Privacy keys held */
#define CHE_MAX_KEYS 192
#define CHE_MAX_DMR_KEYS 64
/** Zones, as scripts/chlist.py */
#define CHE_MAX_ZONES 64
/** Contacts held (DMR, NXDN and P25 names together) */
#define CHE_MAX_CONTACTS 1024
/** TETRA names held. A list with more keeps them as they are */
#define CHE_MAX_TETRA 768
/** Contacts from this index on are TETRA ones, in list order */
#define CHE_TETRA_AT 0x4000
/** The key of a TETRA contact is its SSI with these bits */
#define CHE_KEY_TETRA 0x03000000
/** Longest contact name typed */
#define CHE_CONTACT_NAME_MAX 31
/** A DMR contact's ID is 1 to this; NXDN and P25 ones have type bits above */
#define CHE_DMR_ID_MAX 0xffffff
/** Longest channel name typed, and longest zone name (as chlist.py) */
#define CHE_NAME_MAX 31
#define CHE_ZONE_NAME_MAX 15
/** Largest image a bank holds */
#define CHE_IMAGE_MAX (0x10000 - 0x100)

/** Key algorithm of a DMR Enhanced Privacy key, kept in the DMR extension */
#define CHE_ALG_DMR_EP 3

/** One channel, as the list stores it (struct chlistChannel) and its zone */
struct cheChannel {
    uint32_t rxHz;
    uint32_t txHz;
    const char *name;
    uint8_t mode;      /**< enum opmode */
    uint8_t bandwidth;
    uint8_t flags;
    uint8_t rxTone;
    uint8_t txTone;
    uint8_t toneFlags;
    uint16_t spare;
    uint32_t zones[2]; /**< bit z of the 64: in zone z (che_inZone()) */
    uint8_t scanList;  /**< 0 none, 1 to CHLIST_SCAN_LISTS */
    uint8_t scanFlags; /**< CHLIST_SCAN_SKIP */
};

/** A channel's privacy key */
struct cheKey {
    uint8_t proto;     /**< enum keyringProto */
    uint8_t alg;       /**< enum keyringAlg (DMR Enhanced Privacy too) */
    uint8_t keyId;
    uint8_t keyLen;    /**< bytes of key */
    uint8_t key[32];
};

/** Where an image goes: called with its bytes in order, 0 for success */
typedef int (*cheSink)(void *ctx, const void *data, size_t len);

/**
 * Take the list in use into the editor, if it is not there yet (an empty
 * list is fine: channels can be added to it). The edits of the list's
 * channels kept in the settings (core/chedits.h) are folded in.
 *
 * @return 0, or a negative number: the list is larger than the editor holds.
 */
int che_open(void);

/** @return true if the editor holds a list. */
bool che_isOpen(void);

/** @return true if the editor's list differs from the one in use. */
bool che_dirty(void);

/** Drop the edits: the editor takes the list in use again. */
void che_discard(void);

/** @return the number of channels. */
size_t che_count(void);

/** A channel, NULL past the last */
const struct cheChannel *che_get(size_t i);

/**
 * A channel to change, marks the list edited. Names are set with
 * che_setName().
 */
struct cheChannel *che_edit(size_t i);

/** Give a channel a name (copied; at most CHE_NAME_MAX characters). */
int che_setName(size_t i, const char *name);

/**
 * Insert a channel before position at (at == che_count() appends); its keys
 * stay with the channels they were for.
 *
 * @param at: its place.
 * @param like: the channel's fields; its name is copied, its zones kept.
 * @return its index, or a negative number if the editor is full.
 */
int che_insert(size_t at, const struct cheChannel *like);

/** Delete a channel and its keys. @return 0, or negative if none. */
int che_delete(size_t i);

/**
 * Swap a channel with the one before (dir -1) or after (dir 1).
 *
 * @return its new index, or a negative number at the end.
 */
int che_move(size_t i, int dir);

/**
 * Swap two channels, with their keys and zones.
 *
 * @return 0, or a negative number if one is not there.
 */
int che_swap(size_t i, size_t j);

/** NAC (P25) or -1: NAC + 1 is in the bandwidth and flags bytes. */
int che_nac(const struct cheChannel *c);
void che_setNac(struct cheChannel *c, int nac);

size_t che_zoneCount(void);
const char *che_zoneName(size_t z);
size_t che_zoneSize(size_t z);
/** Add a zone, @return its index or a negative number */
int che_zoneAdd(const char *name);
int che_zoneRename(size_t z, const char *name);
/** Delete a zone: its channels stay (in their other zones, if any). */
int che_zoneDelete(size_t z);
/** @return true if the channel is in the zone. */
bool che_inZone(size_t channel, size_t z);
/** Put a channel in a zone or take it out (a channel can be in several). */
int che_setZone(size_t channel, size_t z, bool in);
/** @return in how many zones a channel is. */
size_t che_zonesOf(size_t channel);

/**
 * A channel's key for a protocol: the first of its own.
 *
 * @return false if it has none.
 */
bool che_key(size_t channel, uint8_t proto, struct cheKey *out);

/**
 * Give a channel the key (replacing its first one for the protocol).
 *
 * @return 0, or a negative number if the editor holds no more keys.
 */
int che_setKey(size_t channel, const struct cheKey *key);

/** Take a channel's first key of a protocol away. */
void che_clearKey(size_t channel, uint8_t proto);

/*
 * Contacts: the names of the list's DMR IDs and talkgroups (DMR_ID), NXDN
 * ones (NXDN_ID) and P25 talkgroups (P25_TG), by key in the order of the
 * image (the ID, with CHLIST_NXDN_NAME or CHLIST_P25_NAME and the P25 flags
 * above it, as chlist.h). DMR contacts can be added, renamed, given another
 * ID and deleted; NXDN and P25 ones can only be renamed, as their talkgroup
 * filters are kept by key and carried over unchanged.
 *
 * TETRA names (TETRA_ID), talkgroups (GSSI) and radios (ISSI, TF_ISSI), are
 * contacts too, indexed from CHE_TETRA_AT in the order of the list. They can
 * be added, renamed, given another SSI, changed from one kind to the other
 * and deleted; their filters, alarm and priority stay.
 */

enum cheContactKind {
    CHE_CT_DMR = 0,
    CHE_CT_GSSI,
    CHE_CT_ISSI,
    CHE_CT_NXDN,
    CHE_CT_P25,
    CHE_CT_NUM
};

/** @return the kind of a contact, or -1 if there is none at the index. */
int che_contactKind(size_t i);

/** @return the number of contacts of a kind. */
size_t che_contactKindCount(uint8_t kind);

/** @return the index of the pos-th contact of a kind, or -1. */
int che_contactKindAt(uint8_t kind, size_t pos);

/** @return the place of a contact among those of its kind, or -1. */
int che_contactKindPos(size_t i);

/**
 * Add a TETRA contact at the end, in no filter.
 *
 * @return its index, or a negative number (-1 the editor is full, -2 no room
 * for names, -3 the SSI is not 1 to 0xffffff or is already listed).
 */
int che_tetraInsert(uint32_t ssi, bool issi, const char *name);

/** @return true if a TETRA contact has this SSI. */
bool che_tetraHas(uint32_t ssi);

/** Make a TETRA contact a radio (ISSI) or a talkgroup (GSSI). */
int che_tetraSetIssi(size_t i, bool issi);

/** @return the number of contacts, the TETRA ones not counted. */
size_t che_contactCount(void);

/**
 * A contact by index, in key order.
 *
 * @param key: destination, the ID with its type bits; NULL if not wanted.
 * @param name: destination, its name; NULL if not wanted.
 * @return false past the last one.
 */
bool che_contact(size_t i, uint32_t *key, const char **name);

/** @return true if the key is a DMR contact's (no type bits). */
bool che_contactIsDmr(uint32_t key);

/**
 * @return the index of the contact with the key, or -1.
 */
int che_contactFind(uint32_t key);

/**
 * Give a contact a name (copied; at most CHE_CONTACT_NAME_MAX characters).
 *
 * @return 0, or a negative number (-1 no such contact, -2 no room for names).
 */
int che_contactSetName(size_t i, const char *name);

/**
 * Give a DMR contact another ID (it moves to its place in key order), or a
 * TETRA one another SSI.
 *
 * @return its new index, or a negative number (-1 no such contact, -2 an
 * NXDN or P25 one, -3 the ID is not 1 to CHE_DMR_ID_MAX or is another contact's).
 */
int che_contactSetId(size_t i, uint32_t id);

/**
 * Add a DMR contact, in its place in key order.
 *
 * @return its index, or a negative number (-1 the editor is full, -2 no room
 * for names, -3 the ID is not 1 to CHE_DMR_ID_MAX or is already listed).
 */
int che_contactInsert(uint32_t id, const char *name);

/**
 * Delete a DMR or TETRA contact.
 *
 * @return 0, or a negative number (-1 no such contact, -2 an NXDN or P25
 * one).
 */
int che_contactDelete(size_t i);

/**
 * Write the list as an image in the format of core/chlist.h.
 *
 * @param sink: gets the bytes in order, once each; NULL only measures.
 * @param ctx: given to sink.
 * @return the image's size, or a negative number (-1 too large for a bank,
 * -2 a sink error, -3 too many strings).
 */
int che_write(cheSink sink, void *ctx);

/*
 * Implemented by the platform (platform/drivers/NVM/chlist_store_c62.c).
 */

/**
 * Store the editor's list, then it can be used from the next start.
 *
 * @return 0, or a negative number (what che_write() says, or -4: the flash
 * failed).
 */
int che_save(void);

/**
 * Forget the edited list: the flashed one is used again from the next start.
 *
 * @return 0, or a negative number if the flash failed.
 */
int che_restore(void);

/** @return true if the list in use is an edited one. */
bool che_isEdited(void);

/** Restart the radio, to use the list just stored. */
void che_restart(void);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_CHLIST_EDIT_H */
