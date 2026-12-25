/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef UI_PALETTE_H
#define UI_PALETTE_H

#include "hwconfig.h"

/*
 * The colours of the screens, by what they are for. With CONFIG_UI_PALETTE in
 * hwconfig.h all of them come from here, soft ones on a near black; without
 * it each is the red, green and blue given where it is used. To change the
 * look of every screen, change this list.
 *
 *     static const color_t received = UI_COLOUR(GREEN, 60, 255, 120);
 */
#ifdef CONFIG_UI_PALETTE

#define UI_BACK_R 5
#define UI_BACK_G 6
#define UI_BACK_B 8

#define UI_PALETTE_BACK { UI_BACK_R, UI_BACK_G, UI_BACK_B, 255 }
#define UI_PALETTE_BAR { 15, 27, 42, 255 }       /* Top and bottom bars */
#define UI_PALETTE_LINE { 42, 47, 54, 255 }      /* Lines, what is unlit */
#define UI_PALETTE_OFF { 90, 97, 107, 255 }      /* What can't be used */
#define UI_PALETTE_MUTED { 154, 163, 174, 255 }  /* Labels, less important */
#define UI_PALETTE_TEXT { 240, 243, 246, 255 }
#define UI_PALETTE_SELECT { 77, 163, 255, 255 }  /* The row chosen */
#define UI_PALETTE_INK { 8, 18, 31, 255 }        /* Text on that row */
#define UI_PALETTE_BLUE { 77, 163, 255, 255 }    /* Calls, talkgroups */
#define UI_PALETTE_GREEN { 124, 227, 139, 255 }  /* Received, good */
#define UI_PALETTE_AMBER { 245, 197, 66, 255 }   /* In use, scanning, warnings */
#define UI_PALETTE_RED { 229, 72, 77, 255 }      /* Transmitting, bad */
#define UI_PALETTE_VIOLET { 181, 156, 255, 255 } /* Heard before, held */

#define UI_COLOUR(name, r, g, b) UI_PALETTE_##name

#else

#define UI_BACK_R 0
#define UI_BACK_G 0
#define UI_BACK_B 0

#define UI_COLOUR(name, r, g, b) \
    {                            \
        r, g, b, 255             \
    }

#endif

#endif /* UI_PALETTE_H */
