/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_UI_TALL

#include <stdio.h>
#include <string.h>
#include "ui/ui_tall.h"
#include "core/heard.h"
#include "core/utils.h"
#include "interfaces/delays.h"

const color_t tallBack = { GFX_SCALED_BACK, GFX_SCALED_BACK, GFX_SCALED_BACK,
                           255 };
const color_t tallMuted = { 150, 150, 150, 255 };
const color_t tallOff = { 88, 88, 88, 255 };
const color_t tallRule = { 70, 70, 70, 255 };
const color_t tallGreen = { 60, 255, 120, 255 };
const color_t tallBlue = { 90, 200, 255, 255 };
const color_t tallTone = { 255, 215, 120, 255 };

const color_t tallBlock = { 16, 16, 16, 255 };

static const color_t bar = { 32, 32, 32, 255 };
static const color_t foot = { 16, 16, 16, 255 };
static const color_t barText = { 200, 200, 200, 255 };
static const color_t unlit = { 40, 40, 40, 255 };
static const color_t red = { 255, 82, 82, 255 };

void tall_bold(int x, int y, enum fullFont font, color_t colour,
               const char *text)
{
    gfxFull_text(x, y, font, TEXT_ALIGN_LEFT, colour, text);
    gfxFull_text(x + 1, y, font, TEXT_ALIGN_LEFT, colour, text);
}

void tall_box(int x, int y, int w, int h, int radius, color_t colour)
{
    /* The rows cut at the top and the bottom: how many, and by how much */
    const int first = radius > 2 ? 3 : radius;
    const int more = radius > 2 ? 2 : radius - 1;
    const int cut = 1 + more;
    if (w < 2 * first + 1 || h < 2 * cut + 1) {
        gfxFull_rect(x, y, w, h, colour);
        return;
    }
    gfxFull_rect(x + first, y, w - 2 * first, 1, colour);
    if (more > 0)
        gfxFull_rect(x + 1, y + 1, w - 2, more, colour);
    gfxFull_rect(x, y + cut, w, h - 2 * cut, colour);
    if (more > 0)
        gfxFull_rect(x + 1, y + h - cut, w - 2, more, colour);
    gfxFull_rect(x + first, y + h - 1, w - 2 * first, 1, colour);
}

void tall_frame(int x, int y, int w, int h, color_t colour)
{
    tall_box(x, y, w, h, 4, colour);
    tall_box(x + 2, y + 2, w - 4, h - 4, 2, tallBack);
}

void tall_block(int y, int h, bool picked)
{
    if (picked) {
        tall_box(2, y, TALL_W - 4, h, 4, tallOff);
        tall_box(3, y + 1, TALL_W - 6, h - 2, 4, tallBlock);
    } else {
        tall_box(2, y, TALL_W - 4, h, 4, tallBlock);
    }
}

void tall_badge(int baseline, const char *letter, bool picked)
{
    static const color_t lavender = { 200, 150, 255, 255 };
    const color_t own = letter[0] == 'A' ? yellow_fab413
                      : letter[0] == 'B' ? tallBlue
                                         : lavender;
    const int size = 16, y = baseline - 13;
    tall_box(TALL_LEFT, y, size, size, 4, own);
    if (!picked)
        tall_box(TALL_LEFT + 1, y + 1, size - 2, size - 2, 3, tallBlock);
    tall_bold(TALL_LEFT + (size - gfxFull_width(FULL_8PT, letter)) / 2,
              baseline, FULL_8PT, picked ? color_black : own, letter);
}

void tall_section(int baseline, color_t colour, const char *title)
{
    const int x = TALL_LEFT + gfxFull_width(FULL_8PT, title) + 8;
    gfxFull_text(TALL_LEFT, baseline, FULL_8PT, TEXT_ALIGN_LEFT, colour,
                 title);
    gfxFull_rect(x, baseline - 4, TALL_RIGHT - x, 1, tallRule);
}

void tall_selected(int y, int h, bool edit)
{
    if (edit)
        tall_frame(3, y, TALL_W - 8, h, color_white);
    else
        tall_box(3, y, TALL_W - 8, h, 4, color_white);
}

void tall_fit(char *text, enum fullFont font, int width)
{
    size_t n = strlen(text);
    if (gfxFull_width(font, text) <= width)
        return;
    while (n > 1 && gfxFull_width(font, text) > width) {
        text[--n] = '\0';
        text[n - 1] = '.';
    }
}

void tall_rule(int y)
{
    gfxFull_rect(0, y, TALL_W, 1, tallRule);
}

/* Baseline that puts capitals in the middle of some rows */
static int middle(int y, int h, enum fullFont font)
{
    return y + (h + gfxFull_capHeight(font)) / 2;
}

/* ---- Status bar and footer ---- */

/* @return the left edge of what was drawn */
/* 17 x 17, a bit for each pixel, the leftmost the lowest */
#define ICON 17
static const uint32_t iconGps[ICON] = {
    0x00030, 0x00078, 0x000fc, 0x0007e, 0x0183c, 0x01c58,
    0x00e80, 0x00700, 0x00f80, 0x005c0, 0x068e0, 0x0f061,
    0x1f801, 0x0fc09, 0x07812, 0x03024, 0x00018 };
static const uint32_t iconKey[ICON] = {
    0x00000, 0x00000, 0x00000, 0x00000, 0x0007c, 0x000fe,
    0x001c7, 0x1ff83, 0x1ff83, 0x161c7, 0x160fe, 0x0007c,
    0x00000, 0x00000, 0x00000, 0x00000, 0x00000 };
static const uint32_t iconLock[ICON] = {
    0x00fe0, 0x01830, 0x01830, 0x01830, 0x01830, 0x07ffc,
    0x07ffc, 0x07efc, 0x07c7c, 0x07efc, 0x07efc, 0x07ffc,
    0x07ffc, 0x07ffc, 0x00000, 0x00000, 0x00000 };
static const uint32_t iconScr[ICON] = {
    0x00000, 0x02000, 0x06000, 0x0f80f, 0x0fc1f, 0x06660,
    0x023c0, 0x00180, 0x023c0, 0x06660, 0x0fc1f, 0x0f80f,
    0x06000, 0x02000, 0x00000, 0x00000, 0x00000 };
static const uint32_t iconVox[ICON] = {
    0x007c0, 0x00fe0, 0x00fe0, 0x00fe0, 0x00fe0, 0x04fe4,
    0x06fec, 0x067cc, 0x03018, 0x01ff0, 0x00380, 0x00100,
    0x00100, 0x01ff0, 0x01ff0, 0x00000, 0x00000 };
static const uint32_t iconMon[ICON] = {
    0x00000, 0x00100, 0x02180, 0x041c0, 0x049e0, 0x091bf,
    0x091ff, 0x091ff, 0x091ff, 0x091bf, 0x049e0, 0x041c0,
    0x02180, 0x00100, 0x00000, 0x00000, 0x00000 };
static const uint32_t iconRec[ICON] = {
    0x00000, 0x00fe0, 0x03018, 0x04004, 0x047c4, 0x08fe2,
    0x09ff2, 0x09ff2, 0x09ff2, 0x08fe2, 0x047c4, 0x04004,
    0x03018, 0x00fe0, 0x00000, 0x00000, 0x00000 };

static void icon(int x, const uint32_t *rows, color_t c)
{
    for (int y = 0; y < ICON; y++)
        for (int i = 0; i < ICON; i++)
            if (rows[y] & (1u << i)) {
                int w = 1;
                while (i + w < ICON && (rows[y] & (1u << (i + w))))
                    w++;
                gfxFull_rect(x + i, (TALL_BAR_H - ICON) / 2 + y, w, 1, c);
                i += w;
            }
}

static int battery(int right)
{
    char text[6];
    uint8_t charge = last_state.charge > 100 ? 100 : last_state.charge;
    uint8_t style = last_state.settings.batteryStyle;
    snprintf(text, sizeof(text), "%u%%", charge);
    /* 0 is the default: on this screen it is the percentage in the battery,
     * and BATTERY_PERCENT_IN_ICON the two side by side */
    if (style == BATTERY_ICON_PERCENT)
        style = BATTERY_PERCENT_IN_ICON;
    else if (style == BATTERY_PERCENT_IN_ICON)
        style = BATTERY_ICON_PERCENT;
    if (style == BATTERY_PERCENT_IN_ICON) {
        static const color_t level = { 96, 96, 96, 255 };
        /* 34 x 14 with the cap, and 2 wider for the three digits of full */
        const int w = charge == 100 ? 36 : 34;
        int x = right - w;
        tall_box(x, 6, w - 2, 14, 3, color_white);
        tall_box(x + 1, 7, w - 4, 12, 2, bar);
        gfxFull_rect(x + w - 2, 11, 2, 4, color_white);
        gfxFull_rect(x + 2, 8, ((w - 6) * charge + 50) / 100, 10,
                     charge <= 15 ? red : level);
        gfxFull_text(x + w / 2 - 1, middle(6, 14, FULL_6PT), FULL_6PT,
                     TEXT_ALIGN_CENTER, color_white, text);
        return x - 5;
    }
    if (style != BATTERY_ICON) {
        gfxFull_text(right, 18, FULL_8PT, TEXT_ALIGN_RIGHT, color_white, text);
        right -= gfxFull_width(FULL_8PT, text) + 5;
    }
    if (style != BATTERY_PERCENT) {
        int x = right - 26;
        tall_box(x, 8, 24, 11, 2, color_white);
        tall_box(x + 1, 9, 22, 9, 1, bar);
        gfxFull_rect(x + 24, 11, 2, 5, color_white);
        gfxFull_rect(x + 2, 10, (20 * charge + 50) / 100, 7,
                     charge <= 15 ? red : color_white);
        right = x - 5;
    }
    return right;
}

/* On a line of text whose baseline is 18 below y. @return where text goes */
static int padlockAt(int x, int y, color_t c)
{
    gfxFull_rect(x + 2, y + 6, 6, 1, c);
    gfxFull_rect(x + 1, y + 7, 2, 5, c);
    gfxFull_rect(x + 7, y + 7, 2, 5, c);
    gfxFull_rect(x, y + 12, 10, 7, c);
    return x + 14;
}

void tall_status(const struct tallStatus *s)
{
    gfxFull_rect(0, 0, TALL_W, TALL_BAR_H, bar);
    int w = gfxFull_width(FULL_8PT, s->tag) + 13;
    tall_box(2, 3, w, TALL_BAR_H - 6, 4, s->tagBg);
    tall_bold(8, middle(0, TALL_BAR_H, FULL_8PT), FULL_8PT, s->tagText,
              s->tag);

    int right = battery(TALL_W - 4);
    int x = w + 9;
    const bool noted = s->note != NULL && s->note[0] != '\0';
    if (s->time != NULL)
        gfxFull_text(x, 18, FULL_8PT, TEXT_ALIGN_LEFT, barText, s->time);
    /* The icons, from the battery leftwards: those that matter most first,
     * so that they are the ones that fit */
    const struct {
        bool on;
        const uint32_t *rows;
        color_t colour;
    } icons[] = {
        { s->keyLock, iconLock, color_white },
        { s->privacy, iconKey, yellow_fab413 },
        { s->saving, iconRec, red },
        { s->vox, iconVox, color_white },
        { s->scrambler, iconScr, yellow_fab413 },
        { s->monitor, iconMon, color_white },
        { s->gps, iconGps, s->gpsFix ? color_white : tallMuted },
    };
    int used = x + (s->time != NULL
                        ? gfxFull_width(FULL_8PT, s->time) + 4
                        : 0);
    for (size_t i = 0; i < sizeof(icons) / sizeof(icons[0]); i++) {
        if (!icons[i].on || right - ICON < used)
            continue;
        right -= ICON;
        icon(right, icons[i].rows, icons[i].colour);
        right -= 2;
    }
    if (s->mode != NULL) {
        /* A tool screen's name, on its own line, and its note after it */
        const int base = TALL_BAR_H + 15;
        gfxFull_rect(0, TALL_BAR_H, TALL_W, TALL_NAME_H, tallBack);
        tall_bold(8, base, FULL_8PT, color_white, s->mode);
        if (noted) {
            char note[24];
            snprintf(note, sizeof(note), "%s", s->note);
            tall_fit(note, FULL_8PT,
                     TALL_W - 24 - gfxFull_width(FULL_8PT, s->mode));
            gfxFull_text(TALL_W - 8, base, FULL_8PT, TEXT_ALIGN_RIGHT,
                         s->noteColour, note);
        }
    }
}

void tall_footer(const char *green, const char *redText)
{
    const int y = middle(TALL_FOOT_Y, TALL_H - TALL_FOOT_Y, FULL_8PT);
    gfxFull_rect(0, TALL_FOOT_Y, TALL_W, TALL_H - TALL_FOOT_Y, foot);
    if (green != NULL) {
        gfxFull_rect(7, TALL_FOOT_Y + 9, 6, 6, tallGreen);
        gfxFull_text(18, y, FULL_8PT, TEXT_ALIGN_LEFT, barText, green);
    }
    if (redText != NULL) {
        int x = TALL_W - 7 - gfxFull_width(FULL_8PT, redText);
        gfxFull_text(x, y, FULL_8PT, TEXT_ALIGN_LEFT, barText, redText);
        gfxFull_rect(x - 11, TALL_FOOT_Y + 9, 6, 6, red);
    }
}

void tall_footerCentre(const char *text)
{
    gfxFull_text(TALL_W / 2 - 6,
                 middle(TALL_FOOT_Y, TALL_H - TALL_FOOT_Y, FULL_8PT), FULL_8PT,
                 TEXT_ALIGN_CENTER, barText, text);
}

/* ---- Menus ---- */

static char title[32];

void tall_title(color_t colour, const char *text)
{
    snprintf(title, sizeof(title), "%s", text);
    char shown[32];
    snprintf(shown, sizeof(shown), "%s", text);
    tall_fit(shown, FULL_10PT, TALL_W - 16);
    gfxFull_text(TALL_W / 2, 21, FULL_10PT, TEXT_ALIGN_CENTER, colour, shown);
}

/*
 * Rows of the C62's menus that this radio does not have yet: the menu, the
 * row it comes after (NULL: first) and its name. In order.
 */
static const struct {
    const char *menu, *after, *name;
} later[] = {
    { "Menu", "Contacts", "Messages" },
    { "Menu", "Contacts", "Activity" },
    { "Settings", "FM", "TETRA" },
    { "Settings", "FM", "NXDN" },
    { "Settings", "FM", "P25" },
    { "Settings", "FM", "dPMR" },
    { "General", "Callsign", "D-STAR rptr" },
    { "General", "Callsign", "D-STAR to" },
    { "Transmit", "Roger beep", "VOX" },
    { "Transmit", "Roger beep", "VOX delay" },
    { "FM", "# in TX", "Save calls" },
};
#define LATER (sizeof(later) / sizeof(later[0]))
_Static_assert(LATER <= 64, "one bit each in missing");

/* What the selected row is for, two lines */
static const struct {
    const char *menu, *name, *line1, *line2;
} notes[] = {
    { "Menu", "Settings", "Radio, screen, sound,", "keys and scan" },
    { "Menu", "Channels", "Pick a saved channel", "" },
    { "Menu", "Programming", "Save, change and delete", "channels" },
    { "Menu", "Zones", "Groups of channels, left", "and right change zone" },
    { "Menu", "Contacts", "Talkgroups, for the", "digital modes" },
    { "Menu", "GPS", "Where you are, height,", "speed and satellites" },
    { "Menu", "Replay", "Play the last calls", "again" },
    { "Menu", "Broadcast", "FM, AM and short wave", "stations" },
    { "Menu", "Weather", "Weather radio in the US", "and Canada, with alerts" },
    { "Menu", "APRS", "Stations nearby: where", "they are, what they say" },
    { "Menu", "Pagers", "Messages sent to pagers", "" },
    { "Menu", "Aircraft", "Text messages of", "airliners (ACARS)" },
    { "Menu", "Pictures", "SSTV, from radio amateurs", "and the space station" },
    { "Menu", "Satellites", "Passes of radio amateur", "satellites, with Doppler" },
    { "Menu", "Tools", "Fast copy, scan, spectrum", "and tests" },
    { "Tools", "Nearby", "Your channels closest to", "where you are" },
    { "Tools", "FM fast copy", "Copies the frequency and", "tone of a radio near you" },
    { "Tools", "DMR fast copy", "Its frequency, colour", "code and talkgroup" },
    { "Tools", "NXDN fast copy", "Its frequency, RAN and", "talkgroup" },
    { "Tools", "P25 fast copy", "Its frequency, NAC and", "talkgroup" },
    { "Tools", "D-STAR fast copy", "Its frequency, and who", "is calling" },
    { "Tools", "YSF fast copy", "Its frequency, and who", "is calling" },
    { "Tools", "dPMR fast copy", "Its frequency, channel", "code and who it calls" },
    { "Tools", "FM tone scan", "Finds the tone of what", "is received" },
    { "Tools", "Scan", "A range, everything or", "your channels" },
    { "Tools", "Fox hunt", "Signal strength, to find", "a transmitter" },
    { "Tools", "Spectrum", "Signals around where", "you are tuned" },
    { "Tools", "TETRA finder", "Looks for TETRA cells", "near you" },
    { "Tools", "TETRA test", "Signal, cell and", "neighbours in figures" },
    { "Tools", "Self test", "Checks the radio's chips", "and keys" },
    { "Menu", "Messages", "TETRA texts and status", "messages heard" },
    { "Menu", "Activity", "TETRA talkgroups, the", "busiest first" },
    { "Menu", "Info", "Version, battery and", "signal" },
    { "Menu", "About", "Who made this", "" },
    { "Settings", "General", "Callsign, step and", "start screen" },
    { "Settings", "Display", "Brightness and when it", "goes dark" },
    { "Settings", "Sound", "Beeps and spoken menus", "" },
    { "Settings", "Custom Keys", "What the keys do", "" },
    { "Settings", "Transmit", "Repeater shift, mic gain", "and time limit" },
    { "Settings", "Scan", "Where and how it scans,", "dual and triple watch" },
    { "Settings", "FM", "Squelch, width, power", "and tones" },
    { "Settings", "TETRA", "Calls, cells and what", "the screen shows" },
    { "Settings", "DMR", "Timeslot and colour code", "received" },
    { "Settings", "GPS", "Turn the receiver on", "" },
    { "Settings", "Time & Date", "The clock on the main", "screens" },
    { "Settings", "Default Settings", "Everything back as new", "" },
    { "General", "Callsign", "Yours, for the digital", "modes" },
    { "General", "Boot message", "Shown when it starts", "" },
    { "General", "Step", "How far the knob moves", "the frequency" },
    { "General", "Low battery", "When to warn", "" },
    { "General", "Bluetooth", "For the console on a", "computer" },
    { "Display", "Brightness", "While you use it", "" },
    { "Display", "Screen off timer", "Off after this long", "without a key" },
    { "Display", "Dim timer", "Dimmed after this long", "without a key" },
    { "Display", "Dim level", "How bright when dimmed", "" },
    { "Display", "Battery", "How the status bar", "shows it" },
    { "Display", "Key guide", "What the keys do, on", "the main screens" },
    { "Display", "Guide rows", "One leaves more room", "for the last calls" },
    { "Display", "Keypad light", "When the keys light up", "" },
    { "Sound", "Key beep", "A short beep when a key", "is pressed" },
    { "Sound", "Voice", "Speaks the menus", "" },
    { "Sound", "Phonetic", "Letters spoken as Alfa,", "Bravo, Charlie" },
    { "Custom Keys", "Key map", "What every key does", "" },
    { "Custom Keys", KEYROW_P1, "The A/B/C key pressed", "" },
    { "Custom Keys", KEYROW_P1_LONG, "The A/B/C key held", "" },
    { "Custom Keys", KEYROW_P2, "The lower side key", "pressed" },
    { "Custom Keys", KEYROW_P2_LONG, "The lower side key held", "" },
    { "Custom Keys", KEYROW_RED, "V/M, or Back, on the", "main screen" },
    { "Custom Keys", KEYROW_RED_LONG, "V/M, or Back, held", "" },
    { "Custom Keys", "Macro Latch", "Hold the side key to", "keep shortcuts open" },
    { "Custom Keys", "Auto lock", "Locks the keys after", "a time" },
    { "Transmit", "Transmit", "Off: the PTT keys do", "nothing" },
    { "Transmit", "Mic gain", "How loud others hear you", "" },
    { "Transmit", "Talk permit", "A beep before you talk", "" },
    { "Transmit", "Roger beep", "A beep when you let go", "" },
    { "Sound", "Speaker boost", "Louder speech in the", "digital modes, not in FM" },
    { "Sound", "Boot sound", "Played when the radio", "is switched on" },
    { "Sound", "Scrambler", "Inverts your voice in FM.", "Same code on both radios" },
    { "Sound", "Voice squelch", "The speaker stays off in", "FM until someone talks" },
    { "Sound", "Morse ID", "A repeater's call sign,", "read from Morse" },
    { "Transmit", "VOX", "Sends when you talk, in", "FM. 10 is most sensitive" },
    { "Transmit", "VOX delay", "Keeps sending this long", "after you stop talking" },
    { "Transmit", "Busy lockout", "No sending while someone", "else is on the channel" },
    { "Transmit", "TX timeout", "Stops a PTT held too", "long" },
    { "Transmit", "Offset", "Between a repeater's two", "frequencies" },
    { "Transmit", "Direction", "Transmit above or below", "" },
    { "Scan", "Scan resume", "When to go on after a", "signal" },
    { "Scan", "Scan", "Which channels", "" },
    { "Scan", "Scan from", "Lowest frequency", "" },
    { "Scan", "Scan to", "Highest frequency", "" },
    { "Scan", "Scan step", "Between frequencies", "" },
    { "Scan", "Watch", "Listens to one or two", "more frequencies" },
    { "Scan", "Frequency B", "The second one watched", "" },
    { "Scan", "Frequency C", "The third one watched", "" },
    { "Scan", "Skipped", "Left out of scans", "" },
    { "FM", "Squelch", "How strong a signal must", "be to be heard" },
    { "FM", "Width", "25 kHz, 12.5 kHz or AM", "" },
    { "FM", "Power", "As your radio's factory", "set the three levels" },
    { "FM", "Tone mode", "Send a tone, wait for", "one, or both" },
    { "FM", "TX tone", "Sent with your voice, to", "open a repeater" },
    { "FM", "RX tone", "Silent unless this tone", "is received" },
    { "FM", "Tone scan", "Finds the tone of what", "is received" },
    { "FM", "# in TX", "What # sends while you", "transmit" },
};
#define NOTES (sizeof(notes) / sizeof(notes[0]))

#define ROW_Y 36
#define ROW_H 24

static uint64_t missing; /* The rows of later[] to show in this menu */

/* Those of this menu, less any it has by now */
static bool findLater(tallEntry getName)
{
    char name[40];
    missing = 0;
    for (size_t i = 0; i < LATER; i++)
        if (strcmp(later[i].menu, title) == 0)
            missing |= 1ull << i;
    for (unsigned n = 0;
         missing != 0 && getName(name, sizeof(name), (uint8_t)n) != -1; n++)
        for (size_t i = 0; i < LATER; i++)
            if (strcmp(later[i].name, name) == 0)
                missing &= ~(1ull << i);
    return missing != 0;
}

static bool hasNotes(void)
{
    for (size_t i = 0; i < NOTES; i++)
        if (strcmp(notes[i].menu, title) == 0)
            return true;
    return false;
}

/* The rows not there yet that come after one (NULL: before the first) */
static unsigned laterAfter(const char *after, const char **names)
{
    unsigned n = 0;
    for (size_t i = 0; i < LATER; i++) {
        if (!(missing & (1ull << i)))
            continue;
        bool here = (after == NULL) ? later[i].after == NULL
                                    : later[i].after != NULL
                                          && strcmp(later[i].after, after) == 0;
        if (here)
            names[n++] = later[i].name;
    }
    return n;
}

static void listRow(int y, bool selected, bool edit, bool off, char *name,
                    const char *value)
{
    color_t c = off ? tallOff : color_white;
    if (selected) {
        tall_selected(y, ROW_H, edit);
        if (!edit)
            c = color_black;
    }
    const int base = middle(y, ROW_H, FULL_9PT);
    enum fullFont vf = FULL_9PT;
    int vw = gfxFull_width(vf, value);
    if (vw + gfxFull_width(FULL_9PT, name) > TALL_W - 24) {
        vf = FULL_8PT;
        vw = gfxFull_width(vf, value);
    }
    tall_fit(name, FULL_9PT, TALL_W - 16 - (vw > 0 ? vw + 8 : 0));
    gfxFull_text(TALL_LEFT, base, FULL_9PT, TEXT_ALIGN_LEFT, c, name);
    tall_text(TALL_RIGHT, base, vf, TEXT_ALIGN_RIGHT, c, value);
}

void tall_list(uint8_t selected, tallEntry getName, tallEntry getValue,
               bool edit)
{
    char name[40], value[40], chosen[40] = "";
    const char *more[LATER];
    const bool full = findLater(getName), noted = hasNotes();
    const unsigned rows = noted ? 9 : 10;

    /* Where the selected row is among all, and how many there are */
    unsigned at = selected, total = 0;
    if (full) {
        total = laterAfter(NULL, more);
        for (unsigned i = 0; getName(name, sizeof(name), (uint8_t)i) != -1;
             i++) {
            if (i == selected)
                at = total;
            total += 1 + laterAfter(name, more);
        }
    }
    unsigned first = _ui_listFirst((uint16_t)at, (uint16_t)rows,
                                   (uint16_t)total);
    /* Not counted: no rows left empty after a longer list's window */
    while (!full && first > 0
           && getName(name, sizeof(name), (uint8_t)(first + rows - 1)) == -1)
        first--;
    /* Rows that can't be chosen show too when the list starts or ends */
    unsigned row = 0;
    if (full) {
        unsigned n = laterAfter(NULL, more);
        if (selected == 0 && at < rows)
            first = 0;
        for (unsigned k = 0; k < n; k++, row++) {
            if (row < first || row >= first + rows)
                continue;
            snprintf(name, sizeof(name), "%s", more[k]);
            listRow(ROW_Y + (int)(row - first) * ROW_H, false, false, true,
                    name, "later");
        }
    }
    for (unsigned i = full ? 0 : first; row < first + rows; i++) {
        if (!full && row == 0)
            row = first;
        if (row >= first + rows
            || getName(name, sizeof(name), (uint8_t)i) == -1)
            break;
        unsigned n = full ? laterAfter(name, more) : 0;
        if (row >= first) {
            value[0] = '\0';
            if (getValue != NULL)
                getValue(value, sizeof(value), (uint8_t)i);
            if (i == selected)
                snprintf(chosen, sizeof(chosen), "%s", name);
            listRow(ROW_Y + (int)(row - first) * ROW_H, i == selected, edit,
                    false, name, value);
        }
        row++;
        for (unsigned k = 0; k < n; k++, row++) {
            if (row < first || row >= first + rows)
                continue;
            snprintf(name, sizeof(name), "%s", more[k]);
            listRow(ROW_Y + (int)(row - first) * ROW_H, false, false, true,
                    name, "later");
        }
    }

    if (total > rows) {
        const int h = (int)rows * ROW_H;
        tall_box(TALL_W - 3, ROW_Y, 3, h, 1, unlit);
        tall_box(TALL_W - 3, ROW_Y + h * (int)first / (int)total, 3,
                 h * (int)rows / (int)total, 1, tallMuted);
    }

    if (!noted)
        return;
    tall_rule(TALL_NOTE_Y);
    for (size_t i = 0; i < NOTES; i++) {
        if (strcmp(notes[i].menu, title) == 0
            && strcmp(notes[i].name, chosen) == 0) {
            gfxFull_text(TALL_LEFT, TALL_NOTE_Y + 18, FULL_8PT, TEXT_ALIGN_LEFT,
                         tallMuted, notes[i].line1);
            gfxFull_text(TALL_LEFT, TALL_NOTE_Y + 36, FULL_8PT, TEXT_ALIGN_LEFT,
                         tallMuted, notes[i].line2);
            break;
        }
    }
}

void tall_row(int y, bool selected, const struct tallRow *r)
{
    static const color_t dark = { 80, 80, 80, 255 };
    int x = TALL_LEFT, right = TALL_RIGHT;
    char text[48];
    /* As in the channel list: a line below, none around the selected row */
    if (selected) {
        gfxFull_rect(TALL_LEFT, y - 1, TALL_RIGHT - TALL_LEFT, 1, tallBack);
        tall_selected(y, TALL_ROW_H, false);
    } else {
        gfxFull_rect(TALL_LEFT, y + TALL_ROW_H - 1, TALL_RIGHT - TALL_LEFT, 1,
                     tallRule);
    }
    if (r->right != NULL) {
        tall_text(right, y + 20, FULL_8PT, TEXT_ALIGN_RIGHT,
                  selected ? color_black : r->rightColour, r->right);
        right -= gfxFull_width(FULL_8PT, r->right) + 8;
    }
    if (r->lock)
        x = padlockAt(x, y, selected ? color_black : yellow_fab413);
    snprintf(text, sizeof(text), "%s", r->left);
    tall_fit(text, FULL_9PT, right - x);
    tall_text(x, y + 20, FULL_9PT, TEXT_ALIGN_LEFT,
                 selected ? color_black : r->leftColour, text);
    snprintf(text, sizeof(text), "%s", r->sub);
    tall_fit(text, FULL_8PT, TALL_RIGHT - TALL_LEFT);
    tall_text(TALL_LEFT, y + 37, FULL_8PT, TEXT_ALIGN_LEFT,
                 selected ? dark : r->subColour, text);
}

enum fullFont tall_largest(const char *text, enum fullFont from, int width)
{
    while (from > FULL_10PT && gfxFull_width(from, text) > width)
        from--;
    return from;
}

void tall_wrap(int y, enum fullFont font, int pitch, color_t colour,
               const char *text)
{
    char line[48];
    while (*text != '\0' && y < TALL_FOOT_Y - 3) {
        while (*text == ' ')
            text++;
        size_t fit = 0, space = 0;
        for (size_t i = 1; i < sizeof(line) && text[i - 1] != '\0'; i++) {
            snprintf(line, sizeof(line), "%.*s", (int)i, text);
            if (gfxFull_width(font, line) > TALL_RIGHT - TALL_LEFT)
                break;
            fit = i;
            if (text[i] == ' ' || text[i] == '\0')
                space = i;
        }
        if (fit == 0)
            break;
        if (space != 0)
            fit = space;
        snprintf(line, sizeof(line), "%.*s", (int)fit, text);
        gfxFull_text(TALL_LEFT, y, font, TEXT_ALIGN_LEFT, colour, line);
        text += fit;
        y += pitch;
    }
}

void tall_progress(int y, unsigned percent, color_t colour)
{
    const int w = TALL_RIGHT - TALL_LEFT;
    tall_box(TALL_LEFT, y, w, 8, 2, unlit);
    tall_box(TALL_LEFT, y, w * (int)(percent > 100 ? 100 : percent) / 100, 8,
             2, colour);
}

/* ---- Signal ---- */

/* What a meter spans, from -127 dBm */
#define METER_DB 57
#define METER_H 4
/* The inside of a box's width */
#define EDGE_X 3
#define EDGE_W (TALL_W - 2 * EDGE_X)

/** How much of a meter that wide a signal lights */
static int span(int dbm, int width)
{
    const int n = (dbm + 127) * width / METER_DB;
    return n < 0 ? 0 : n > width ? width : n;
}

/** The same for what was received: nothing below S1, where it is noise */
static int heardSpan(rssi_t rssi, int width, bool shown)
{
    return shown && rssiToSlevel(rssi) > 0 ? span(rssi, width) : 0;
}

static int opensAt(uint8_t squelch)
{
    return -127 + squelch * 66 / 15;
}

/** The mark where the squelch opens, over a meter whose top is y */
static void squelchMark(int x, int y, int h, bool past)
{
    gfxFull_rect(x, y - 2, 2, h + 2, past ? color_white : tallMuted);
}

/** Rows of a box's edge: unlit from x to as far from the other side, lit up
 * to 'end' */
static void edgeRows(int x, int y, int h, int end, color_t colour)
{
    gfxFull_rect(x, y, TALL_W - 2 * x, h, unlit);
    gfxFull_rect(x, y, end - x, h, colour);
}

/** The meter as the bottom edge of a box, inside its outline if it has one,
 * following its round corners */
static void edge(int y, int h, bool picked, int lit, uint8_t squelch,
                 color_t colour)
{
    const int end = EDGE_X + lit;
    const int top = y + h - METER_H - (picked ? 1 : 0);
    if (picked) {
        edgeRows(EDGE_X, top, 1, end, colour);
        edgeRows(EDGE_X + 1, top + 1, 2, end, colour);
        edgeRows(EDGE_X + 3, top + 3, 1, end, colour);
    } else {
        edgeRows(EDGE_X, top, 3, end, colour);
        edgeRows(EDGE_X + 2, top + 3, 1, end, colour);
    }
    if (squelch == 0)
        return;
    const int at = span(opensAt(squelch), EDGE_W);
    /* Clear of the corners */
    const int x = EDGE_X + at;
    squelchMark(x < 6 ? 6 : x > TALL_W - 8 ? TALL_W - 8 : x, top, METER_H,
                lit > at);
}

void tall_edge(int y, int h, rssi_t rssi, uint8_t squelch, color_t colour,
               bool shown)
{
    edge(y, h, false, heardSpan(rssi, EDGE_W, shown), squelch, colour);
}

void tall_sLevel(char *buf, size_t len, rssi_t rssi)
{
    unsigned s = rssiToSlevel(rssi);
    if (s > 9)
        snprintf(buf, len, "S9+");
    else
        snprintf(buf, len, "S%u", s);
}

int tall_reading(int baseline, rssi_t rssi, color_t colour, bool shown)
{
    char text[8] = "S0";
    if (shown)
        tall_sLevel(text, sizeof(text), rssi);
    gfxFull_text(TALL_RIGHT, baseline, FULL_8PT, TEXT_ALIGN_RIGHT,
                 strcmp(text, "S0") == 0 ? tallMuted : colour, text);
    return gfxFull_width(FULL_8PT, text);
}

void tall_meter(int y, rssi_t rssi, uint8_t squelch, color_t colour,
                bool shown)
{
    /* Room for "S9+" after it */
    const int w = TALL_RIGHT - TALL_LEFT - 34;
    const int lit = heardSpan(rssi, w, shown);
    tall_box(TALL_LEFT, y + 2, w, METER_H, 1, unlit);
    if (lit > 0)
        tall_box(TALL_LEFT, y + 2, lit, METER_H, 1, colour);
    if (squelch != 0) {
        const int at = span(opensAt(squelch), w);
        squelchMark(TALL_LEFT + (at > w - 2 ? w - 2 : at), y + 2, METER_H,
                    lit > at);
    }
    tall_reading(y + 9, rssi, colour, shown);
}

void tall_squelch(uint8_t level, rssi_t rssi)
{
    char text[16] = "Off";
    if (level != 0)
        snprintf(text, sizeof(text), "%u", level);
    gfxFull_text(TALL_W / 2, 100, FULL_24PT, TEXT_ALIGN_CENTER, color_white,
                 text);
    for (int i = 0; i < 9; i++) {
        /* Arrows either side */
        gfxFull_rect(52 + i, 82 - i, 1, 2 * i + 1, tallMuted);
        gfxFull_rect(TALL_W - 53 - i, 82 - i, 1, 2 * i + 1, tallMuted);
    }
    for (int i = 0; i < 15; i++)
        tall_box(TALL_LEFT + i * 15, 124, 12, 10, 2,
                 i < level ? color_white : unlit);
    gfxFull_text(TALL_LEFT, 153, FULL_8PT, TEXT_ALIGN_LEFT, tallMuted, "open");
    gfxFull_text(TALL_RIGHT, 153, FULL_8PT, TEXT_ALIGN_RIGHT, tallMuted,
                 "tight");
    tall_rule(166);

    const int opens = opensAt(level);
    const color_t c = (level == 0 || rssi >= opens) ? tallGreen : color_white;
    gfxFull_text(TALL_LEFT, 189, FULL_9PT, TEXT_ALIGN_LEFT, tallMuted,
                 "Signal now");
    snprintf(text, sizeof(text), "%ld dBm", (long)rssi);
    gfxFull_text(TALL_RIGHT, 189, FULL_9PT, TEXT_ALIGN_RIGHT, c, text);
    tall_meter(204, rssi, level, c, true);
    gfxFull_text(TALL_LEFT, 242, FULL_9PT, TEXT_ALIGN_LEFT, tallMuted,
                 "Opens at");
    if (level == 0)
        snprintf(text, sizeof(text), "always");
    else
        snprintf(text, sizeof(text), "%d dBm", opens);
    gfxFull_text(TALL_RIGHT, 242, FULL_9PT, TEXT_ALIGN_RIGHT, yellow_fab413,
                 text);
    gfxFull_text(TALL_LEFT, 270, FULL_8PT, TEXT_ALIGN_LEFT, tallMuted,
                 "Or type it: 110 is -110 dBm");
}

/* ---- Shortcuts ---- */

void tall_cell(uint8_t col, uint8_t row, uint8_t span, const char *key,
               const char *keyRight, const char *label, const char *value)
{
    const int x = col * 80, y = row * 80, w = span * 80;
    if (col + span < 3)
        gfxFull_rect(x + w, y, 1, 80, tallRule);
    if (row < 3)
        gfxFull_rect(x, y + 79, w, 1, tallRule);
    if (label == NULL)
        return;
    /* The label and the value as one block, in the middle of the box */
    gfxFull_text(x + w / 2, y + 35, FULL_8PT, TEXT_ALIGN_CENTER, tallMuted,
                 label);
    if (value != NULL) {
        enum fullFont f = FULL_12PT;
        if (gfxFull_width(f, value) > w - 8)
            f = FULL_9PT;
        gfxFull_text(x + w / 2, y + 62, f, TEXT_ALIGN_CENTER, color_white,
                     value);
    }
    if (key != NULL)
        gfxFull_text(x + 6, y + 16, FULL_8PT, TEXT_ALIGN_LEFT, yellow_fab413,
                     key);
    if (keyRight != NULL)
        gfxFull_text(x + w - 6, y + 16, FULL_8PT, TEXT_ALIGN_RIGHT,
                     yellow_fab413, keyRight);
}

/* ---- Main screen ---- */

/** The font of a frequency's last two digits */
static enum fullFont tailOf(enum fullFont font)
{
    return font >= FULL_24PT ? FULL_9PT
         : font >= FULL_16PT ? FULL_7PT
         : font >= FULL_12PT ? FULL_6PT
                             : FULL_5PT;
}

static bool digit(char c)
{
    return c >= '0' && c <= '9';
}

void tall_text(int x, int y, enum fullFont font, textAlign_t align,
               color_t colour, const char *text)
{
    /* After the third decimal of five, 0 without a frequency */
    size_t head = 0;
    for (const char *p = strchr(text, '.'); p != NULL && head == 0;
         p = strchr(p + 1, '.')) {
        size_t n = 0;
        while (digit(p[1 + n]))
            n++;
        if (n == 5 && p != text && digit(p[-1]))
            head = (size_t)(p - text) + 4;
    }
    char part[48];
    if (head == 0 || head >= sizeof(part)) {
        gfxFull_text(x, y, font, align, colour, text);
        return;
    }
    const enum fullFont small = tailOf(font);
    const char tail[3] = { text[head], text[head + 1], '\0' };
    const char *rest = text + head + 2;
    snprintf(part, sizeof(part), "%.*s", (int)head, text);
    const int first = gfxFull_width(font, part) + 1;
    const int second = gfxFull_width(small, tail);
    if (align != TEXT_ALIGN_LEFT) {
        const int all = first + second + gfxFull_width(font, rest);
        x -= align == TEXT_ALIGN_CENTER ? all / 2 : all;
    }
    gfxFull_text(x, y, font, TEXT_ALIGN_LEFT, colour, part);
    gfxFull_text(x + first, y, small, TEXT_ALIGN_LEFT, colour, tail);
    gfxFull_text(x + first + second, y, font, TEXT_ALIGN_LEFT, colour, rest);
}

int tall_freq(int x, int y, enum fullFont font, uint32_t hz, color_t colour)
{
    char t[12];
    snprintf(t, sizeof(t), "%lu.%03lu", (unsigned long)(hz / 1000000),
             (unsigned long)(hz % 1000000 / 1000));
    gfxFull_text(x, y, font, TEXT_ALIGN_LEFT, colour, t);
    x += gfxFull_width(font, t) + 3;
    const enum fullFont tail = tailOf(font);
    snprintf(t, sizeof(t), "%02lu", (unsigned long)(hz % 1000 / 10));
    gfxFull_text(x, y, tail, TEXT_ALIGN_LEFT, colour, t);
    return x + gfxFull_width(tail, t);
}

void tall_typing(const char *what, const char *digits, uint8_t missing)
{
    gfxFull_rect(0, TALL_BAR_H, TALL_W, TALL_FOOT_Y - TALL_BAR_H, tallBack);
    gfxFull_text(TALL_W / 2, 90, FULL_9PT, TEXT_ALIGN_CENTER, tallMuted, what);
    const int wide = gfxFull_width(FULL_18PT, "0");
    int x = (TALL_W - gfxFull_width(FULL_18PT, digits) - missing * wide) / 2;
    gfxFull_text(x, 150, FULL_18PT, TEXT_ALIGN_LEFT, yellow_fab413, digits);
    x += gfxFull_width(FULL_18PT, digits);
    for (; missing > 0; missing--, x += wide)
        gfxFull_rect(x + 3, 150, wide - 5, 3, yellow_fab413);
}

/** Details one after the other, as many as fit */
static void details(int x, int y, int end, const struct tallDetail *d)
{
    char t[24];
    for (unsigned i = 0; i < 4 && d[i].value != NULL; i++) {
        const int label = d[i].label[0] == '\0'
                            ? 0 : gfxFull_width(FULL_7PT, d[i].label) + 4;
        snprintf(t, sizeof(t), "%s", d[i].value);
        int wide = gfxFull_width(FULL_7PT, t);
        if (x + label + wide > end) {
            /* A caller's place is shortened rather than left out */
            if (i != 0 || label != 0)
                break;
            /* Its parts are two spaces apart: whole ones go from the end */
            for (size_t n = strlen(t);
                 n > 2 && gfxFull_width(FULL_7PT, t) > end - x; n--)
                if (t[n - 2] == ' ' && t[n - 3] == ' ')
                    t[n - 3] = '\0';
            tall_fit(t, FULL_7PT, end - x);
            wide = gfxFull_width(FULL_7PT, t);
        }
        if (label != 0)
            gfxFull_text(x, y, FULL_7PT, TEXT_ALIGN_LEFT, tallMuted,
                         d[i].label);
        tall_text(x + label, y, FULL_7PT, TEXT_ALIGN_LEFT, d[i].colour, t);
        x += label + wide + 9;
    }
}

/** The zone at the end of a line, between arrows if left and right change
 * it. @return where it starts */
static int zoneAt(int end, int baseline, const char *name, bool keys,
                  color_t colour)
{
    const int right = end;
    char t[24];
    snprintf(t, sizeof(t), "%s", name);
    tall_fit(t, FULL_7PT, keys ? 94 : 110);
    if (keys)
        end -= 9;
    const int x = end - gfxFull_width(FULL_7PT, t);
    gfxFull_text(end, baseline, FULL_7PT, TEXT_ALIGN_RIGHT, colour, t);
    if (!keys)
        return x;
    for (int i = 0; i < 4; i++) {
        gfxFull_rect(right - 1 - i, baseline - 5 - i, 1, 2 * i + 1,
                     colour);
        gfxFull_rect(x - 9 + i, baseline - 5 - i, 1, 2 * i + 1, colour);
    }
    return x - 9;
}

int tall_side(int y, enum tallShare share, const struct tallSide *s)
{
    /* The large line, who talks, the two lines below, the block's height, to
     * the next block */
    static const uint8_t places[3][6] = { { 54, 75, 79, 97, 112, 114 },
                                          { 45, 63, 64, 80, 91, 95 },
                                          { 38, 55, 55, 0, 64, 68 } };
    static const enum fullFont names[] = { FULL_18PT_BOLD, FULL_16PT_BOLD,
                                           FULL_12PT_BOLD };
    static const enum fullFont freqs[] = { FULL_24PT, FULL_16PT, FULL_12PT };
    const uint8_t *at = places[share];
    const int height = at[4];
    const int width = TALL_RIGHT - TALL_LEFT;
    char t[48];

    tall_block(y, height, s->outlined);

    int x = TALL_LEFT;
    if (s->letter != NULL) {
        tall_badge(y + 16, s->letter, s->picked);
        x = 30;
    }
    if (s->mode != NULL) {
        gfxFull_text(x, y + 17, FULL_8PT, TEXT_ALIGN_LEFT, color_white,
                     s->mode);
        x += gfxFull_width(FULL_8PT, s->mode) + 7;
    }
    int end = TALL_RIGHT;
    if (s->state != NULL) {
        snprintf(t, sizeof(t), "%s", s->state);
        tall_fit(t, FULL_8PT, end - x);
        gfxFull_text(end, y + 17, FULL_8PT, TEXT_ALIGN_RIGHT, s->stateColour,
                     t);
        end -= gfxFull_width(FULL_8PT, t) + 7;
    }
    if (s->where != NULL && end > x + 12) {
        snprintf(t, sizeof(t), "%s", s->where);
        tall_fit(t, FULL_8PT, end - x);
        gfxFull_text(x, y + 17, FULL_8PT, TEXT_ALIGN_LEFT, tallMuted, t);
    }

    /* With three the reading is by the name */
    int room = width;
    if (share == TALL_THREE) {
        if (s->level >= 0)
            snprintf(t, sizeof(t), "Mic");
        else
            tall_sLevel(t, sizeof(t), s->rssi);
        if (s->signal || s->level >= 0)
            gfxFull_text(TALL_RIGHT, y + at[0], FULL_8PT, TEXT_ALIGN_RIGHT,
                         s->meterColour, t);
        room -= 30;
    }

    /* A line lower with room for a frequency this large */
    const int lower = (share == TALL_ONE && s->name == NULL) ? 4 : 0;
    if (s->name == NULL) {
        tall_freq(share == TALL_ONE ? 6 : TALL_LEFT, y + at[0] + 2 * lower,
                  freqs[share], s->hz, s->colour);
    } else {
        enum fullFont f = names[share];
        snprintf(t, sizeof(t), "%s", s->name);
        while (f > FULL_12PT_BOLD && gfxFull_width(f, t) > room)
            f--;
        tall_fit(t, f, room);
        gfxFull_text(TALL_LEFT, y + at[0] - (s->who != NULL ? 5 : 0), f,
                     TEXT_ALIGN_LEFT, s->colour, t);
    }

    /* A call has who talks for the first line, then the frequency */
    int first = 0;
    if (s->who != NULL) {
        const enum fullFont f = share == TALL_ONE ? FULL_10PT : FULL_7PT;
        end = TALL_RIGHT;
        if (s->whom != NULL) {
            snprintf(t, sizeof(t), "%s", s->whom);
            tall_fit(t, FULL_8PT, 100);
            gfxFull_text(end, y + at[1], FULL_8PT, TEXT_ALIGN_RIGHT, tallMuted,
                         t);
            end -= gfxFull_width(FULL_8PT, t) + 8;
        }
        snprintf(t, sizeof(t), "%s", s->who);
        tall_fit(t, f, end - TALL_LEFT);
        gfxFull_text(TALL_LEFT, y + at[1], f, TEXT_ALIGN_LEFT, color_white, t);
        first = 1;
    }
    for (int i = first; i < 2 && at[2 + i] != 0; i++) {
        const int line = y + at[2 + i] + lower;
        end = TALL_RIGHT;
        /* The meter's reading ends the last line, the rest has what is
         * left */
        if (i == 1 && s->level >= 0) {
            gfxFull_text(end, line, FULL_8PT, TEXT_ALIGN_RIGHT,
                         s->meterColour, "Mic");
            end -= gfxFull_width(FULL_8PT, "Mic") + 8;
        } else if (i == 1) {
            end -= tall_reading(line, s->rssi, s->meterColour, s->signal) + 8;
        }
        if (s->right[i] != NULL) {
            snprintf(t, sizeof(t), "%s", s->right[i]);
            tall_fit(t, FULL_7PT, 110);
            gfxFull_text(end, line, FULL_7PT, TEXT_ALIGN_RIGHT,
                         s->rightColour[i], t);
            end -= gfxFull_width(FULL_7PT, t) + 8;
        }
        /* Three blocks have one line */
        if (s->zone != NULL && (i == 1 || at[3] == 0))
            end = zoneAt(end, line, s->zone, s->zoneKeys, tallMuted) - 6;
        x = TALL_LEFT;
        if (i == first && s->name != NULL) {
            snprintf(t, sizeof(t), "%lu.%05lu",
                     (unsigned long)(s->hz / 1000000),
                     (unsigned long)(s->hz % 1000000 / 10));
            tall_text(x, line, FULL_7PT, TEXT_ALIGN_LEFT, color_white, t);
            x += gfxFull_width(FULL_7PT, t) + 6;
        }
        details(x, line, end, s->line[i]);
    }

    const bool mic = s->level >= 0;
    edge(y, height, s->outlined,
         mic ? s->level * EDGE_W / 255
             : heardSpan(s->rssi, EDGE_W, s->signal),
         mic ? 0 : s->squelch, s->meterColour);
    return y + at[5];
}

void tall_details(int y, const struct tallDetail *d, unsigned count)
{
    static const uint8_t left[] = { TALL_LEFT, 84, 162, TALL_RIGHT + 6 };
    char t[24];

    tall_block(y, TALL_DETAILS_H((int)(count + 2) / 3), false);
    for (unsigned i = 0; i < count; i++) {
        int x = left[i % 3];
        const int end = left[i % 3 + 1] - 6;
        const int line = y + 16 + (int)(i / 3) * 17;
        const int label =
            d[i].label[0] != '\0' ? gfxFull_width(FULL_7PT, d[i].label) + 5 : 0;
        snprintf(t, sizeof(t), "%s", d[i].value);
        if (x + label + gfxFull_width(FULL_7PT, t) <= end) {
            gfxFull_text(x, line, FULL_7PT, TEXT_ALIGN_LEFT, tallMuted,
                         d[i].label);
            x += label;
        }
        tall_fit(t, FULL_7PT, end - x);
        gfxFull_text(x, line, FULL_7PT, TEXT_ALIGN_LEFT, d[i].colour, t);
    }
}

/** Two small arrows, up and down, around the middle of a key's cell */
static void arrows(int middleX, int baseline, color_t colour)
{
    for (int i = 0; i < 5; i++) {
        gfxFull_rect(middleX - 8 - i, baseline - 7 + i, 2 * i + 1, 1, colour);
        gfxFull_rect(middleX + 8 - i, baseline - 3 - i, 2 * i + 1, 1, colour);
    }
}

int tall_guideRows(void)
{
    const settings_t *s = &last_state.settings;
    return s->keyGuideOff ? 0 : s->keyGuideOne ? 1 : 2;
}

int tall_guideTop(int rows)
{
    return rows == 0 ? TALL_FOOT_Y : TALL_H - 2 - rows * TALL_GUIDE_H;
}

bool tall_lastFits(int y)
{
    return y + 4 <= tall_guideTop(tall_guideRows());
}

void tall_guide(const struct tallKey *k, int rows, bool dim)
{
    const int wide = (TALL_W - 4) / TALL_GUIDE_COLS;
    const int rowH = TALL_GUIDE_H, y = tall_guideTop(rows);
    const int count = rows * TALL_GUIDE_COLS;

    tall_block(y, rows * rowH, false);
    for (int i = 1; i < TALL_GUIDE_COLS; i++)
        gfxFull_rect(2 + i * wide, y, 1, rows * rowH, tallRule);
    for (int i = 1; i < rows; i++)
        gfxFull_rect(2, y + i * rowH, TALL_W - 4, 1, tallRule);

    for (int i = 0; i < count; i++) {
        const int x = 2 + i % TALL_GUIDE_COLS * wide + wide / 2;
        const int top = y + i / TALL_GUIDE_COLS * rowH;
        const bool off = dim || k[i].label == NULL;
        const color_t c = off ? tallOff : k[i].colour;
        if (k[i].key != NULL)
            gfxFull_text(x, top + 16, FULL_7PT, TEXT_ALIGN_CENTER, c,
                         k[i].key);
        else
            arrows(x, top + 16, c);
        if (k[i].label == NULL)
            continue;
        gfxFull_text(x, top + 32, FULL_7PT, TEXT_ALIGN_CENTER,
                     off ? tallOff : color_white, k[i].label);
    }
}

void tall_heard(int y)
{
    if (!tall_lastFits(y + TALL_LAST_FIRST))
        return;
    tall_section(y + TALL_LAST_TITLE, tallMuted, "Last heard");
    y += TALL_LAST_FIRST;
    if (heard_get(0) == NULL)
        gfxFull_text(TALL_LEFT, y, FULL_8PT, TEXT_ALIGN_LEFT, tallOff,
                     "Nothing yet");
    for (unsigned i = 0; tall_lastFits(y); i++, y += TALL_LAST_H) {
        const struct heardEntry *e = heard_get(i);
        if (e == NULL)
            break;
        char t[20];
        if (e->name[0] != '\0')
            snprintf(t, sizeof(t), "%s", e->name);
        else
            snprintf(t, sizeof(t), "%lu.%05lu",
                     (unsigned long)(e->hz / 1000000),
                     (unsigned long)(e->hz % 1000000 / 10));
        tall_fit(t, FULL_8PT, 112);
        tall_text(TALL_LEFT, y, FULL_8PT, TEXT_ALIGN_LEFT, color_white, t);
        tall_sLevel(t, sizeof(t), e->rssi);
        gfxFull_text(128, y, FULL_8PT, TEXT_ALIGN_LEFT, tallMuted, t);
        unsigned long s = (unsigned long)((uint32_t)(getTick() - e->when) / 1000);
        if (s < 60)
            snprintf(t, sizeof(t), "%lu s", s);
        else if (s < 3600)
            snprintf(t, sizeof(t), "%lu min", s / 60);
        else
            snprintf(t, sizeof(t), "%lu h", s / 3600);
        gfxFull_text(TALL_RIGHT, y, FULL_8PT, TEXT_ALIGN_RIGHT, tallMuted, t);
    }
}

#endif /* CONFIG_UI_TALL */
