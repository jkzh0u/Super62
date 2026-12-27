/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The screens that go by where the radio is: Menu > Tools > Nearby
 * (CONFIG_NEARBY), the channels closest by, and Menu > Satellites
 * (CONFIG_SATELLITES), their passes. Their lists are in the UI's scratch
 * memory (CONFIG_UI_SCRATCH_SECTION), filled in while they are open.
 */

#ifndef UI_PLACES_H
#define UI_PLACES_H

#include <stdbool.h>
#include "core/input.h"
#include "ui/ui_default.h"

#ifdef __cplusplus
extern "C" {
#endif

/** What a key asked for, beyond what these screens do themselves */
#define PLACES_STAY (-1)
#define PLACES_BACK (-2) /**< Leave the screens */

/** Note the GPS position, if it has one: from every status event */
void places_track(void);

#ifdef CONFIG_NEARBY
void nearby_open(void);

/** @return PLACES_STAY, PLACES_BACK, or the place in the list of the channel
 * to go to. */
int nearby_key(kbd_msg_t msg);

void _ui_drawNearby(ui_state_t *ui_state);
#endif

#ifdef CONFIG_SATELLITES
void sats_open(void);
int sats_key(kbd_msg_t msg);

/**
 * From every status event while on their screens: works out passes, a few
 * steps at a time.
 *
 * @return true while listening to a satellite, its downlink in *hz.
 */
bool sats_tick(uint32_t *hz);

void _ui_drawSatellites(ui_state_t *ui_state);
void _ui_drawSatellite(ui_state_t *ui_state);
#endif

#ifdef __cplusplus
}
#endif

#endif /* UI_PLACES_H */
