/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "core/scan_skip.h"
#include <stdlib.h>
#include <inttypes.h>
#include "core/utils.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"
#include "core/places.h"
#include "ui/ui_small.h"
#ifdef CONFIG_UI_TALL
#include "ui/ui_tall.h"
#endif
#include "core/roger_beep.h"
#include "core/fm_privacy.h"
#include "core/vox.h"
#ifdef CONFIG_STARTUP_SOUND
#include "core/startup_sound.h"
#endif
#ifdef CONFIG_CHLIST
#include "core/chlist.h"
#endif
#ifdef CONFIG_DMR_TX
#include "protocols/DMR/DmrTx.h"
#endif
#ifdef CONFIG_NXDN_TX
#include "protocols/NXDN/NxdnTx.h"
#endif
#ifdef CONFIG_DPMR_TX
#include "protocols/DPMR/DpmrTx.h"
#endif
#ifdef CONFIG_P25_TX
#include "protocols/P25/P25Tx.h"
#endif
#include "protocols/TETRA/TetraCallRec.h"
#include "protocols/TETRA/TetraHunt.h"
#include "protocols/TETRA/TetraStatus.h"
#include "interfaces/audio.h"
#ifdef CONFIG_MEMCH
#include "core/memch.h"
#endif
#include "interfaces/nvmem.h"
#include "interfaces/cps_io.h"
#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "core/memory_profiling.h"
#include "core/input.h"
#include "ui/ui_strings.h"
#include "core/voicePromptUtils.h"

#ifdef PLATFORM_TTWRPLUS
#include "drivers/baseband/SA8x8.h"
#endif

/* UI main screen helper functions, their implementation is in "ui_main.c" */
extern void _ui_drawMainBottom();
extern const char* _ui_getToneEnabledString(bool tone_tx_enable,
                            bool tone_rx_enable, bool use_abbreviation);

static char priorSelectedMenuName[MAX_ENTRY_LEN] = "\0";
static char priorSelectedMenuValue[MAX_ENTRY_LEN] = "\0";
static bool priorEditMode = false;
static uint32_t lastValueUpdate=0;

const char *const display_timer_values[] =
{
    "OFF",
    "5 s",
    "10 s",
    "15 s",
    "20 s",
    "25 s",
    "30 s",
    "1 min",
    "2 min",
    "3 min",
    "4 min",
    "5 min",
    "15 min",
    "30 min",
    "45 min",
    "1 hour"
};
void _ui_reset_menu_anouncement_tracking()
 {
     *priorSelectedMenuName='\0';
     *priorSelectedMenuValue='\0';
 }

static bool DidSelectedMenuItemChange(char* menuName, char* menuValue)
{
    // menu name can't be empty.
    if ((menuName == NULL) || (*menuName == '\0'))
        return false;

    // If value is supplied it can't be empty but it does not have to be supplied.
    if ((menuValue != NULL) && (*menuValue == '\0'))
        return false;

    if (strcmp(menuName, priorSelectedMenuName) != 0)
    {
        strcpy(priorSelectedMenuName, menuName);
        if (menuValue != NULL)
            strcpy(priorSelectedMenuValue, menuValue);
        else
            *priorSelectedMenuValue = '\0'; // reset it since we've changed menu item.

        return true;
    }

    if ((menuValue != NULL) && (strcmp(menuValue, priorSelectedMenuValue) != 0))
    {
        // avoid chatter when value changes rapidly!
    uint32_t now=getTick();

        uint32_t interval=now - lastValueUpdate;
        lastValueUpdate = now;
        if (interval < 1000)
            return false;
        strcpy(priorSelectedMenuValue, menuValue);
        return true;
    }

    return false;
}
/*
Normally we determine if we should say the word menu if a menu entry has no
associated value that can be changed.
There are some menus however with no associated value which are not submenus,
e.g. the entries under Channels, contacts, Info,
which are navigable but not modifyable.
*/
static bool ScreenContainsReadOnlyEntries(int menuScreen)
{
    switch (menuScreen)
    {
    case MENU_CHANNEL:
    case MENU_CONTACTS:
    case MENU_INFO:
        return true;
    }
    return false;
}

static void announceMenuItemIfNeeded(char* name, char* value, bool editMode)
{
    if (state.settings.vpLevel < vpLow)
        return;

    if ((name == NULL) || (*name == '\0'))
        return;

    if (DidSelectedMenuItemChange(name, value) == false)
        return;

    // Stop any prompt in progress and/or clear the buffer.
    vp_flush();

    vp_announceText(name, vpqDefault);
// We determine if we should say the word Menu as follows:
// The name has no  associated value ,
// i.e. does not represent a modifyable name/value pair.
// We're not in edit mode.
// The screen is navigable but entries  are readonly.
    if (!value && !editMode && !ScreenContainsReadOnlyEntries(state.ui_screen))
        vp_queueStringTableEntry(&currentLanguage->menu);

    if (editMode)
        vp_queuePrompt(PROMPT_EDIT);
    if ((value != NULL) && (*value != '\0'))
        vp_announceText(value, vpqDefault);

    vp_play();
}

/** A menu screen's title, at the top */
static void _ui_title(color_t color, const char *fmt, ...)
{
    char text[32];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
#ifdef CONFIG_UI_TALL
    tall_title(color, text);
#else
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color, "%s",
              text);
#endif
}

/** What the green (or NULL) and red keys do, at the bottom of a page */
static void _ui_keysHint(point_t pos, color_t color, const char *green,
                         const char *red)
{
#ifdef CONFIG_UI_TALL
    (void) pos;
    (void) color;
    char left[16] = "", right[16];
    sniprintf(right, sizeof(right), "%s", red);
    right[0] = (char) toupper((unsigned char) right[0]);
    if(green != NULL)
        sniprintf(left, sizeof(left), "%s", green);
    left[0] = (char) toupper((unsigned char) left[0]);
    tall_footer((green != NULL) ? left : NULL, right);
#else
    if(green != NULL)
        gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, color,
                  "Green: %s  Red: %s", green, red);
    else
        gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, color, "Red: %s", red);
#endif
}

/**
 * Width of a text in pixels. gfx_getTextWidth() stops counting at the
 * screen width: measure a few letters at a time.
 */
static uint16_t _ui_menuTextWidth(fontSize_t font, const char *text)
{
    char part[5];
    uint16_t width = 0;
    size_t len = strlen(text);

    for (size_t i = 0; i < len; i += sizeof(part) - 1) {
        snprintf(part, sizeof(part), "%s", text + i);
        width += gfx_getTextWidth(font, part);
    }
    return width;
}

/**
 * Print a menu line of a name and its value, the value on the right. When
 * both do not fit, the value goes a size smaller, and if still too long
 * the name is cut short: they never overlap.
 */
static void _ui_printNameValue(point_t pos, color_t color, char *name,
                               const char *value)
{
    const uint16_t gap = 6;
    /* The room between the paddings on both sides */
    const uint16_t room = CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad;
    fontSize_t valueFont = layout.menu_font;
    uint16_t nameW = _ui_menuTextWidth(layout.menu_font, name);
    uint16_t valueW = _ui_menuTextWidth(valueFont, value);

    if (nameW + gap + valueW > room
        && valueFont > FONT_SIZE_5PT) {
        valueFont = (fontSize_t)(valueFont - 1);
        valueW = _ui_menuTextWidth(valueFont, value);
    }

    size_t len = strlen(name);
    while (len > 1 && nameW + gap + valueW > room) {
        name[--len] = '\0';
        name[len - 1] = '.';
        nameW = _ui_menuTextWidth(layout.menu_font, name);
    }

    gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT, color, "%s", name);
    // As text: a value may hold a %
    gfx_print(pos, valueFont, TEXT_ALIGN_RIGHT, color, "%s", value);
}

#ifdef CONFIG_UI_STATUS_BAR
/*
 * Menu lists above the soft key footer: rows a pixel shorter, so that as
 * many fit as before, the selected one on blue
 */
#define LIST_FIRST_Y 33
#define LIST_ROW_H 15
/* The selected row: white, black text, as before the status bar */
static const color_t listSelected = { 255, 255, 255, 255 };
#endif

/** The row chosen in a list: filled, or an outline while edited */
static void _ui_selectBar(point_t at, uint16_t h, color_t colour, bool full)
{
#ifdef CONFIG_UI_TALL
    (void)colour;
    tall_selected(at.y * 3 / 2, h * 3 / 2, !full);
#else
    small_selected(at, h, colour, full);
#endif
}

/** A box to type in */
static void _ui_typeBox(point_t at, uint16_t w, uint16_t h)
{
#ifdef CONFIG_UI_TALL
    tall_frame(at.x * 3 / 2, at.y * 3 / 2, w * 3 / 2, h * 3 / 2, color_white);
#else
    gfx_drawRect(at, w, h, color_white, false);
#endif
}

/** Where the rows of a menu list start, how tall each is, how many fit */
static void _ui_listRows(point_t *pos, uint16_t *rowH, uint8_t *rows)
{
#ifdef CONFIG_UI_STATUS_BAR
    pos->x = layout.line1_pos.x;
    pos->y = LIST_FIRST_Y;
    *rowH = LIST_ROW_H;
    *rows = (UI_FOOTER_Y - (LIST_FIRST_Y - LIST_ROW_H + 3)) / LIST_ROW_H;
#else
    *pos = layout.line1_pos;
    *rowH = layout.menu_h;
    *rows = (CONFIG_SCREEN_HEIGHT - 1 - pos->y) / layout.menu_h + 1;
#endif
}

uint16_t _ui_listFirst(uint16_t sel, uint16_t rows, uint16_t count)
{
    /* One list is on screen at a time: one window for all of them */
    static uint16_t top;

    if (rows == 0)
        rows = 1;
    if (sel < top)
        top = sel;
    else if (sel >= top + rows)
        top = sel - rows + 1;
    if (count > 0 && top + rows > count)
        top = (count > rows) ? count - rows : 0;
    return top;
}

void _ui_drawMenuList(uint8_t selected, int (*getCurrentEntry)(char *buf, uint8_t max_len, uint8_t index))
{
#ifdef CONFIG_UI_TALL
    char chosen[MAX_ENTRY_LEN] = "";
    if((*getCurrentEntry)(chosen, sizeof(chosen), selected) != -1)
        announceMenuItemIfNeeded(chosen, NULL, false);
    tall_list(selected, getCurrentEntry, NULL, false);
    _ui_drawFooter("Select", "Back");
    return;
#endif
    point_t pos;
    uint16_t row_h;
    // Number of menu entries that fit in the screen height
    uint8_t entries_in_screen;
    _ui_listRows(&pos, &row_h, &entries_in_screen);
    uint8_t scroll = _ui_listFirst(selected, entries_in_screen, 0);
    char entry_buf[MAX_ENTRY_LEN] = "";
    color_t text_color = color_white;
    for(int item=0, result=0; (result == 0) && (item < entries_in_screen); item++)
    {
        // Call function pointer to get current menu entry string
        result = (*getCurrentEntry)(entry_buf, sizeof(entry_buf), item+scroll);
        if(result != -1)
        {
            text_color = color_white;
            if(item + scroll == selected)
            {
                // Draw rectangle under selected item, compensating for text height
                point_t rect_pos = {0, pos.y - row_h + 3};
                #ifdef CONFIG_UI_STATUS_BAR
                text_color = color_black;
                _ui_selectBar(rect_pos, row_h, listSelected, true);
                #else
                text_color = color_black;
                _ui_selectBar(rect_pos, row_h, color_white, true);
                #endif
                announceMenuItemIfNeeded(entry_buf, NULL, false);
            }
            gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT, text_color, entry_buf);
            pos.y += row_h;
        }
    }
    #ifdef CONFIG_UI_STATUS_BAR
    _ui_drawFooter("Select", "Back");
    #endif
}

void _ui_drawMenuListValue(ui_state_t* ui_state, uint8_t selected,
                           int (*getCurrentEntry)(char *buf, uint8_t max_len, uint8_t index),
                           int (*getCurrentValue)(char *buf, uint8_t max_len, uint8_t index))
{
#ifdef CONFIG_UI_TALL
    char name[MAX_ENTRY_LEN] = "";
    char value[MAX_ENTRY_LEN] = "";
    bool changed = priorEditMode != ui_state->edit_mode;
    priorEditMode = ui_state->edit_mode;
    if(changed)
        priorSelectedMenuName[0] = '\0';
    if((!ui_state->edit_mode || changed)
       && ((*getCurrentEntry)(name, sizeof(name), selected) != -1)
       && ((*getCurrentValue)(value, sizeof(value), selected) != -1))
        announceMenuItemIfNeeded(name, value, ui_state->edit_mode);
    tall_list(selected, getCurrentEntry, getCurrentValue, ui_state->edit_mode);
    _ui_drawFooter(ui_state->edit_mode ? "Set" : "Select",
                   ui_state->edit_mode ? "Cancel" : "Back");
    return;
#endif
    point_t pos;
    uint16_t row_h;
    // Number of menu entries that fit in the screen height
    uint8_t entries_in_screen;
    _ui_listRows(&pos, &row_h, &entries_in_screen);
    uint8_t scroll = _ui_listFirst(selected, entries_in_screen, 0);
    char entry_buf[MAX_ENTRY_LEN] = "";
    char value_buf[MAX_ENTRY_LEN] = "";
    color_t text_color = color_white;
    for(int item=0, result=0; (result == 0) && (item < entries_in_screen); item++)
    {
        // Call function pointer to get current menu entry string
        result = (*getCurrentEntry)(entry_buf, sizeof(entry_buf), item+scroll);
        // Call function pointer to get current entry value string
        result = (*getCurrentValue)(value_buf, sizeof(value_buf), item+scroll);
        if(result != -1)
        {
            text_color = color_white;
            if(item + scroll == selected)
            {
                // Draw rectangle under selected item, compensating for text height
                // If we are in edit mode, draw a hollow rectangle
                bool full_rect = true;
                #ifdef CONFIG_UI_STATUS_BAR
                // White, black text; editing: a white outline
                color_t rect_color = listSelected;
                text_color = color_black;
                #else
                color_t rect_color = color_white;
                text_color = color_black;
                #endif
                if(ui_state->edit_mode)
                {
                    text_color = color_white;
                    full_rect = false;
                }
                point_t rect_pos = {0, pos.y - row_h + 3};
                _ui_selectBar(rect_pos, row_h, rect_color, full_rect);
                bool editModeChanged = priorEditMode != ui_state->edit_mode;
                priorEditMode = ui_state->edit_mode;
                // force the menu item to be spoken  when the edit mode changes.
                // E.g. when pressing Enter on Display Brightness etc.
                if (editModeChanged)
                    priorSelectedMenuName[0]='\0';
                if (!ui_state->edit_mode || editModeChanged)
                {// If in edit mode, only want to speak the char being entered,,
            //not repeat the entire display.
                    announceMenuItemIfNeeded(entry_buf, value_buf,
                                             ui_state->edit_mode);
                }
            }
            _ui_printNameValue(pos, text_color, entry_buf, value_buf);
            pos.y += row_h;
        }
    }
    #ifdef CONFIG_UI_STATUS_BAR
    if(ui_state->edit_mode)
        _ui_drawFooter("Set", "Cancel");
    else
        _ui_drawFooter("Select", "Back");
    #endif
}

int _ui_getMenuTopEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= menu_num) return -1;
    sniprintf(buf, max_len, "%s", menu_items[index]);
    return 0;
}

int _ui_getSettingsEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_num) return -1;
    sniprintf(buf, max_len, "%s",
              settings_items[_ui_settingsItemAt(index,
                                                last_state.channel.mode)]);
    return 0;
}

int _ui_getDisplayEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= display_num) return -1;
    sniprintf(buf, max_len, "%s", display_items[index]);
    return 0;
}

int _ui_getDisplayValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= display_num) return -1;
    uint8_t value = 0;
    switch(index)
    {
#ifdef CONFIG_SCREEN_BRIGHTNESS
        case D_BRIGHTNESS:
            value = last_state.settings.brightness;
            break;
#endif
#ifdef CONFIG_SCREEN_CONTRAST
        case D_CONTRAST:
            value = last_state.settings.contrast;
            break;
#endif
        case D_TIMER:
            sniprintf(buf, max_len, "%s",
                     display_timer_values[last_state.settings.display_timer]);
            return 0;
        case D_DIM_TIMER:
            sniprintf(buf, max_len, "%s",
                     display_timer_values[last_state.settings.dimTimer]);
            return 0;
        case D_DIM_LEVEL: {
            uint8_t pct = last_state.settings.dimLevel;
            sniprintf(buf, max_len, "%u%%",
                      (pct == 0) ? DIM_LEVEL_DEFAULT : pct);
            return 0;
        }
        case D_BATTERY: {
#ifdef CONFIG_UI_TALL
            static const char *const styles[] = { "% in icon", "Icon", "%",
                                                  "Icon, %" };
#else
            static const char *const styles[] = { "Icon, %", "Icon", "%",
                                                  "% in icon" };
#endif
            sniprintf(buf, max_len, "%s",
                      styles[last_state.settings.batteryStyle & 3]);
            return 0;
        }
        case D_KEYPAD: {
            static const char *const lights[] = { "Auto", "Full",
                                                  "Off" };
            sniprintf(buf, max_len, "%s",
                      lights[last_state.settings.keypadLight % 3]);
            return 0;
        }
#ifdef CONFIG_UI_TALL
        case D_KEY_GUIDE:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.keyGuideOff ? "Off" : "On");
            return 0;
        case D_GUIDE_ROWS:
            sniprintf(buf, max_len, "%u",
                      last_state.settings.keyGuideOne ? 1 : 2);
            return 0;
#endif
    }
    sniprintf(buf, max_len, "%d", value);
    return 0;
}

#ifdef CONFIG_GPS
int _ui_getSettingsGPSEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_gps_num) return -1;
    sniprintf(buf, max_len, "%s", settings_gps_items[index]);
    return 0;
}

int _ui_getSettingsGPSValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_gps_num) return -1;
    switch(index)
    {
        case G_ENABLED:
            sniprintf(buf, max_len, "%s", (last_state.settings.gps_enabled) ?
                                                      currentLanguage->on  :
                                                      currentLanguage->off);
            break;
#ifdef CONFIG_RTC
        case G_SET_TIME:
            sniprintf(buf, max_len, "%s", (last_state.settings.gpsSetTime) ?
                                               currentLanguage->on :
                                               currentLanguage->off);
            break;
        case G_TIMEZONE:
        {
            int8_t tz_hr = (last_state.settings.utc_timezone / 2);
            int8_t tz_mn = (last_state.settings.utc_timezone % 2) * 5;
            char   sign  = ' ';

            if(last_state.settings.utc_timezone > 0)
            {
                sign = '+';
            }
            else if(last_state.settings.utc_timezone < 0)
            {
                sign   = '-';
                tz_hr *= (-1);
                tz_mn *= (-1);
            }

            sniprintf(buf, max_len, "%c%d.%d", sign, tz_hr, tz_mn);
        }
            break;
#endif
    }
    return 0;
}
#endif

/* In ui.c */
extern uint8_t _ui_radioChoices(uint8_t item);
extern uint8_t _ui_radioChoiceNow(uint8_t item);
extern const char *_ui_radioGroupTitle(void);
extern const uint16_t tx_timeouts[];
extern const uint8_t n_tx_timeouts;
extern const freq_t offset_presets[];
extern const char *const offset_hints[];
extern const uint8_t n_offset_presets;

/* The programmable keys' actions (enum p2Key) */
static const char *const p2Names[P2_KEYS] = { "Replay", "Monitor", "Reverse",
                                              "Scan", "Dual-Watch", "Power",
                                              "Key lock", "Spectrum",
                                              "Nothing", "Torch", "TG hold",
                                              "DW A/B", "Step size",
                                              "Zones", "Keep freq",
                                              "Chan/VFO", "TETRA finder",
                                              "Tone scan", "Skip in scan",
                                              "Weather" };

/** A step of the frequency, in kHz */
static void _ui_stepName(char *buf, uint8_t max_len, uint32_t st)
{
    char k[12];

    freq_stepKhz(k, sizeof(k), st);
    sniprintf(buf, max_len, "%s kHz", k);
}

#ifdef CONFIG_FM_SCRAMBLER
/** A voice scrambler code: off, or its number and inversion frequency */
static void _ui_scramblerName(char *buf, uint8_t max_len, uint8_t code)
{
    if (code == 0 || code > FM_SCRAMBLER_CODES)
        sniprintf(buf, max_len, "Off");
    else
        sniprintf(buf, max_len, "%u: %u Hz", code, fmScrambler_hz(code));
}
#endif

/** A transmit timeout: off, or seconds then minutes */
static void _ui_txTimeoutName(char *buf, uint8_t max_len, uint8_t n)
{
    if (n == 0 || n > n_tx_timeouts) {
        sniprintf(buf, max_len, "Off");
        return;
    }
    uint16_t sec = tx_timeouts[n - 1];
    if (sec < 60)
        sniprintf(buf, max_len, "%u s", sec);
    else
        sniprintf(buf, max_len, "%u min", sec / 60);
}

/** A microphone gain, in steps of 3 dB */
static void _ui_micGainName(char *buf, uint8_t max_len, int steps)
{
    if (steps == 0)
        sniprintf(buf, max_len, "Normal");
    else
        sniprintf(buf, max_len, "%+d dB", steps * 3);
}

/**
 * The name of one of a setting's choices, in the list they open as
 * (_ui_radioChoices()).
 */
static void _ui_radioChoiceName(uint8_t item, uint8_t choice, char *buf,
                                uint8_t max_len)
{
    switch (item) {
        case R_STEP:
            _ui_stepName(buf, max_len, freq_steps[choice % n_freq_steps]);
            return;
#ifdef CONFIG_STARTUP_SOUND
        case R_BOOT_SOUND:
            sniprintf(buf, max_len, "%s", startupSound_name(choice));
            return;
#endif
#ifdef CONFIG_ROGER_BEEP
        case R_TALK_PERMIT:
            sniprintf(buf, max_len, "%s", talkPermit_name(choice));
            return;
        case R_ROGER_BEEP:
            sniprintf(buf, max_len, "%s", rogerBeep_name(choice));
            return;
#endif
#ifdef CONFIG_PROG_KEYS
        case R_P2_KEY:
        case R_P2_LONG:
        case R_RED_SHORT:
        case R_RED_LONG:
#ifdef CONFIG_P1_KEY
        case R_P1_KEY:
        case R_P1_LONG:
#endif
            sniprintf(buf, max_len, "%s", p2Names[settings_keyActAt(choice)]);
            return;
#endif
#ifdef CONFIG_FM_SCRAMBLER
        case R_FM_SCRAMBLER:
            _ui_scramblerName(buf, max_len, choice);
            return;
#endif
        case R_TX_TIMEOUT:
            _ui_txTimeoutName(buf, max_len, choice);
            return;
        case R_MIC_GAIN:
            _ui_micGainName(buf, max_len, (int)choice - MIC_GAIN_MAX);
            return;
        case R_OFFSET:
        {
            if (choice >= n_offset_presets) {
                sniprintf(buf, max_len, "Your own");
                return;
            }
            freq_t hz = offset_presets[choice];
            char v[12];
            if (hz == 0)
                sniprintf(v, sizeof(v), "None");
            else if (hz % 1000000 == 0)
                sniprintf(v, sizeof(v), "%lu MHz", (unsigned long)(hz / 1000000));
            else if (hz >= 1000000)
                sniprintf(v, sizeof(v), "%lu.%lu MHz",
                          (unsigned long)(hz / 1000000),
                          (unsigned long)(hz % 1000000 / 100000));
            else
                sniprintf(v, sizeof(v), "%lu kHz", (unsigned long)(hz / 1000));
            sniprintf(buf, max_len, "%s  %s", v, offset_hints[choice]);
            return;
        }
#ifdef CONFIG_SCAN
        case R_SCAN_STEP:
            if (choice == 0 || choice > n_freq_steps)
                sniprintf(buf, max_len, "VFO step");
            else
                _ui_stepName(buf, max_len, freq_steps[choice - 1]);
            return;
#endif
        default:
            buf[0] = '\0';
            return;
    }
}

int _ui_getAccessibilityValueName(char *buf, uint8_t max_len, uint8_t index);

/* The row of the setting whose choices are open */
static uint8_t pickerRow;

/** A row of the open list of choices: the one set marked */
static int _ui_getPickerEntry(char *buf, uint8_t max_len, uint8_t index)
{
    uint8_t item = _ui_radioItemAt(last_state.ui_screen, pickerRow);
    if (index >= _ui_radioChoices(item))
        return -1;
    char name[24];
    _ui_radioChoiceName(item, index, name, sizeof(name));
    sniprintf(buf, max_len, "%s %s",
              (index == _ui_radioChoiceNow(item)) ? ">" : " ", name);
    return 0;
}

int _ui_getRadioEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= _ui_radioRows(last_state.ui_screen)) return -1;
    sniprintf(buf, max_len, "%s",
              settings_radio_items[_ui_radioItemAt(last_state.ui_screen,
                                                   index)]);
    return 0;
}

#ifdef CONFIG_SCAN
/** A frequency of Settings > Radio in MHz (462.5625), or what 0 means */
static void _ui_menuFreq(char *buf, uint8_t max_len, uint32_t hz,
                         const char *none)
{
    if (hz == 0)
        sniprintf(buf, max_len, "%s", none);
    else
        sniprintf(buf, max_len, "%lu.%04lu", (unsigned long)(hz / 1000000),
                  (unsigned long)(hz % 1000000 / 100));
}
#endif

int _ui_getRadioValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= _ui_radioRows(last_state.ui_screen))
        return -1;
    index = _ui_radioItemAt(last_state.ui_screen, index);

    switch(index)
    {
        case R_CALLSIGN:
            sniprintf(buf, max_len, "%s",
                      (last_state.settings.callsign[0] != '\0')
                          ? last_state.settings.callsign : "-");
            return 0;
#ifdef CONFIG_SPK_BOOST
        case R_SPK_BOOST:
            sniprintf(buf, max_len, "%u", (last_state.settings.spkBoost % 3) + 1);
            return 0;
#endif
#ifdef CONFIG_PROG_KEYS
#ifdef CONFIG_P1_KEY
        case R_P1_KEY:
            sniprintf(buf, max_len, "%s",
                      p2Names[settings_p1Short(&last_state.settings)]);
            return 0;
        case R_P1_LONG:
            sniprintf(buf, max_len, "%s",
                      p2Names[settings_keyLong(last_state.settings.p1Long)]);
            return 0;
#endif
        case R_P2_KEY:
            sniprintf(buf, max_len, "%s",
                      p2Names[last_state.settings.p2Key % P2_KEYS]);
            return 0;
        case R_P2_LONG: {
            uint8_t l = settings_keyLong(last_state.settings.p2Long);
            sniprintf(buf, max_len, "%s",
                      (l == P2_NONE && last_state.settings.p2Key == P2_REPLAY)
                          ? "Stop replay" : p2Names[l]);
            return 0;
        }
        case R_RED_SHORT:
            sniprintf(buf, max_len, "%s",
                      p2Names[settings_redShort(&last_state.settings)]);
            return 0;
        case R_RED_LONG:
            sniprintf(buf, max_len, "%s",
                      p2Names[settings_redLong(&last_state.settings)]);
            return 0;
#endif
#ifdef CONFIG_STARTUP_SOUND
        case R_BOOT_SOUND:
            sniprintf(buf, max_len, "%s",
                      startupSound_name(last_state.settings.bootSound));
            return 0;
#endif
        case R_BOOT_MSG:
            sniprintf(buf, max_len, "%s",
                      (last_state.settings.bootMsg[0] != '\0')
                          ? last_state.settings.bootMsg : "-");
            return 0;
        case R_LOW_BAT:
            if (last_state.settings.lowBatPct == 0)
                sniprintf(buf, max_len, "Off");
            else
                sniprintf(buf, max_len, "%u%%", last_state.settings.lowBatPct);
            return 0;
        case R_KEY_BEEP:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.keyBeep ? "On" : "Off");
            return 0;
#ifdef CONFIG_BLUETOOTH
        case R_BLUETOOTH:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.bluetooth ? "On" : "Off");
            return 0;
#endif
        case R_TX_OFF:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.txOff ? "Off" : "On");
            return 0;
        case R_BUSY_LOCKOUT:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.busyLockout ? "On" : "Off");
            return 0;
        case R_KEEP_FREQ:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.vfoKeepFreq ? "Keep freq"
                                                      : "Mode's own");
            return 0;
        case R_VOICE:
            return _ui_getAccessibilityValueName(buf, max_len, A_LEVEL);
        case R_PHONETIC:
            return _ui_getAccessibilityValueName(buf, max_len, A_PHONETIC);
        case R_MACRO_LATCH:
            return _ui_getAccessibilityValueName(buf, max_len, A_MACRO_LATCH);
        case R_KEY_MAP:
            sniprintf(buf, max_len, ">");
            return 0;
        case R_AUTO_LOCK:
            if (last_state.settings.autoLock == 0)
                sniprintf(buf, max_len, "Off");
            else
                sniprintf(buf, max_len, "%u s", last_state.settings.autoLock);
            return 0;
#ifdef CONFIG_FM_SCRAMBLER
        case R_FM_SCRAMBLER:
            _ui_scramblerName(buf, max_len, last_state.settings.fmScrambler);
            return 0;
#endif
#ifdef CONFIG_FM_VSC
        case R_FM_VSC:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.fmVsc ? "On" : "Off");
            return 0;
#endif
#ifdef CONFIG_MORSE_ID
        case R_MORSE_ID:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.morseIdOff ? "Off" : "On");
            return 0;
#endif
        case R_TX_TIMEOUT:
            _ui_txTimeoutName(buf, max_len, last_state.settings.txTimeout);
            return 0;
        case R_MIC_GAIN:
            _ui_micGainName(buf, max_len, last_state.settings.micGain);
            return 0;
#ifdef CONFIG_DV_TX
        case R_DSTAR_RPT:
            sniprintf(buf, max_len, "%.8s",
                      (last_state.settings.dstarRpt[0] != '\0')
                          ? last_state.settings.dstarRpt : "Direct");
            return 0;
        case R_DSTAR_UR:
            sniprintf(buf, max_len, "%.8s",
                      (last_state.settings.dstarUr[0] != '\0')
                          ? last_state.settings.dstarUr : "CQCQCQ");
            return 0;
#endif
#ifdef CONFIG_SCAN
        case R_SCAN_SKIPPED:
            if (scanSkip_count() == 0)
                sniprintf(buf, max_len, "None");
            else
                sniprintf(buf, max_len, "%u, clear", scanSkip_count());
            return 0;
#endif
#ifdef CONFIG_ROGER_BEEP
        case R_TALK_PERMIT:
            sniprintf(buf, max_len, "%s",
                      talkPermit_name(last_state.settings.talkPermit));
            return 0;
        case R_ROGER_BEEP:
            sniprintf(buf, max_len, "%s",
                      rogerBeep_name(last_state.settings.rogerBeep));
            return 0;
#endif
#ifdef CONFIG_VOX
        case R_VOX:
            if (last_state.settings.voxLevel == 0)
#ifdef CONFIG_UI_TALL
                sniprintf(buf, max_len, "Off");
#else
                sniprintf(buf, max_len, "%s", currentLanguage->off);
#endif
            else
                sniprintf(buf, max_len, "%u", last_state.settings.voxLevel);
            return 0;
        case R_VOX_DELAY: {
            uint32_t ms = vox_hangMs(last_state.settings.voxDelay);
            if (ms % 1000 == 0)
                sniprintf(buf, max_len, "%lu s", (unsigned long)(ms / 1000));
            else
                sniprintf(buf, max_len, "%lu.%lu s", (unsigned long)(ms / 1000),
                          (unsigned long)(ms % 1000 / 100));
            return 0;
        }
#endif
#ifdef CONFIG_SCAN
        case R_SCAN_MODES:
            sniprintf(buf, max_len, "%s", last_state.settings.scanAllModes ?
                                          "All modes" : "This mode");
            return 0;
        case R_SCAN_RESUME: {
            static const char *names[] = { "Carrier", "Time", "Stop" };
            uint8_t r = last_state.settings.scanResume;
            sniprintf(buf, max_len, "%s",
                      names[(r < SCAN_RESUME_NUM) ? r : 0]);
            return 0;
        }
        case R_SCAN_LO:
            _ui_menuFreq(buf, max_len, last_state.settings.scanRangeLo,
                         "Band start");
            return 0;
        case R_SCAN_HI:
            _ui_menuFreq(buf, max_len, last_state.settings.scanRangeHi,
                         "Band end");
            return 0;
        case R_SCAN_STEP: {
            uint8_t n = last_state.settings.scanRangeStep;
            if ((n == 0) || (n > n_freq_steps)) {
                sniprintf(buf, max_len, "VFO step");
            } else {
                _ui_stepName(buf, max_len, freq_steps[n - 1]);
            }
            return 0;
        }
        case R_DW:
            sniprintf(buf, max_len, "%s",
#ifdef CONFIG_TRIPLE_WATCH
                      last_state.settings.dwEnabled > 1 ? "Triple" :
                      last_state.settings.dwEnabled     ? "Dual" : "Off");
#else
                      last_state.settings.dwEnabled ? "On" : "Off");
#endif
            return 0;
        case R_DW_FREQ:
            _ui_menuFreq(buf, max_len, last_state.settings.dwFreq, "Not set");
            return 0;
#ifdef CONFIG_TRIPLE_WATCH
        case R_TW_FREQ:
            _ui_menuFreq(buf, max_len, last_state.settings.twFreq, "Not set");
            return 0;
#endif
#endif
        default:
            break;
    }

    // A mode on or off
    uint8_t mode = _ui_radioItemMode(index);
    if(mode != OPMODE_NONE)
    {
#ifdef CONFIG_EXTRA_RAM
        if(rtx_needsExtraRam(mode) && !platform_extraRam())
        {
            sniprintf(buf, max_len, "No memory");
            return 0;
        }
#endif
        sniprintf(buf, max_len, "%s",
                  settings_modeOff(&last_state.settings, mode) ? "Off" : "On");
        return 0;
    }

    // Only returning the sign
    if(index == R_DIRECTION)
    {
        buf[0] = (last_state.channel.tx_frequency >= last_state.channel.rx_frequency) ? '+' : '-';
        buf[1] = '\0';

        return 0;
    }

    // Return an x.y string
    uint32_t value  = 0;
    switch(index)
    {
        case R_OFFSET:
        {
            uint32_t txFreq = last_state.channel.tx_frequency;
            uint32_t rxFreq = last_state.channel.rx_frequency;

            // Yes, we're basically reinventing the abs() here. The problem is
            // that abs() works on signed integers and using it would mean
            // casting values back and forth between signed and unsigned.
            if(txFreq > rxFreq)
                value = txFreq - rxFreq;
            else
                value = rxFreq - txFreq;
        }
            break;

        case R_STEP:
            value = freq_steps[last_state.step_index];
            break;
    }

    uint32_t div    = 1;
    char     prefix = ' ';

    if(value >= 1000000)
    {
        prefix = 'M';
        div    = 1000000;
    }
    else if(value >= 1000)
    {
        prefix = 'k';
        div    = 1000;
    }

    // NOTE: casts are there only to squelch -Wformat warnings on the
    // sniprintf.
    char str[16];
    sniprintf(str, sizeof(str), "%u.%u", (unsigned int)(value / div),
                                        (unsigned int)(value % div));
    stripTrailingZeroes(str);
    sniprintf(buf, max_len, "%s%cHz", str, prefix);

    return 0;
}

#ifdef CONFIG_M17
int _ui_getM17EntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_m17_num) return -1;
    sniprintf(buf, max_len, "%s", settings_m17_items[index]);
    return 0;
}

int _ui_getM17ValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_m17_num)
        return -1;

    switch(index)
    {
        case M17_METATEXT:
            // limit display to 8 characters
            if (strlen(last_state.settings.M17_meta_text) > 7)
            {
                char tmp[8];
                memcpy(tmp, last_state.settings.M17_meta_text, 7);
                tmp[7] = 0;
                // append asterisk to indicate more characters than displayed
                sniprintf(buf, max_len, "%s*", tmp);
            }
            else
                sniprintf(buf, max_len, "%s", last_state.settings.M17_meta_text);
        break;

        case M17_CAN:
            sniprintf(buf, max_len, "%d", last_state.settings.m17_can);
            break;
        case M17_CAN_RX:
            sniprintf(buf, max_len, "%s", (last_state.settings.m17_can_rx) ?
                                                           currentLanguage->on :
                                                           currentLanguage->off);
            break;
#ifdef CONFIG_TETRA_CALLREC
        case M17_SAVE_CALLS:
            sniprintf(buf, max_len, "%s",
                      (last_state.settings.saveModes & (1u << OPMODE_M17)) ?
                          currentLanguage->on : currentLanguage->off);
            break;
#endif
    }

    return 0;
}
#endif

void _ui_toneName(char *buf, size_t len, uint8_t index, bool dcs, bool inv)
{
#ifdef CONFIG_DCS
    if (dcs) {
        sniprintf(buf, len, "D%03o%c", dcs_code[index % DCS_CODE_NUM],
                  inv ? 'I' : 'N');
        return;
    }
#else
    (void)dcs;
    (void)inv;
#endif
    uint16_t tone = ctcss_tone[index % CTCSS_FREQ_NUM];
    sniprintf(buf, len, "%d.%d", tone / 10, tone % 10);
}

void _ui_stepTone(uint8_t *index, bool *dcs, bool *inv, int step)
{
#ifdef CONFIG_DCS
    const int count = CTCSS_FREQ_NUM + 2 * DCS_CODE_NUM;
    int pos = !*dcs  ? (*index % CTCSS_FREQ_NUM)
            : !*inv ? CTCSS_FREQ_NUM + (*index % DCS_CODE_NUM)
                    : CTCSS_FREQ_NUM + DCS_CODE_NUM + (*index % DCS_CODE_NUM);
#else
    const int count = CTCSS_FREQ_NUM;
    int pos = *index % CTCSS_FREQ_NUM;
#endif
    pos = (pos + count + step) % count;
    *dcs = pos >= CTCSS_FREQ_NUM;
    *inv = pos >= CTCSS_FREQ_NUM + DCS_CODE_NUM;
    *index = (uint8_t)(!*dcs ? pos
                       : (pos - CTCSS_FREQ_NUM) % DCS_CODE_NUM);
}

/*
 * Tone picker (Settings > FM > TX tone or RX tone): first the kind, Off,
 * CTCSS, then with CONFIG_DCS DCS normal and inverted, then a list of the
 * kind's tones or codes. Every choice has a position: Off first, the CTCSS
 * tones, the DCS codes normal, then inverted.
 */

/* First position of each kind */
#define TP_CTCSS 1
#define TP_DCS (TP_CTCSS + CTCSS_FREQ_NUM)
#define TP_DCS_INV (TP_DCS + DCS_CODE_NUM)

uint16_t _ui_tonePickCount(void)
{
#ifdef CONFIG_DCS
    return TP_DCS_INV + DCS_CODE_NUM;
#else
    return TP_DCS;
#endif
}

uint8_t _ui_tonePickKinds(void)
{
#ifdef CONFIG_DCS
    return TP_KIND_DCS_INV + 1;
#else
    return TP_KIND_CTCSS + 1;
#endif
}

uint16_t _ui_tonePickStart(uint8_t kind)
{
    switch (kind) {
        case TP_KIND_CTCSS:
            return TP_CTCSS;
        case TP_KIND_DCS:
            return TP_DCS;
        case TP_KIND_DCS_INV:
            return TP_DCS_INV;
        default:
            return 0;
    }
}

uint16_t _ui_tonePickEnd(uint8_t kind)
{
    if (kind + 1 >= _ui_tonePickKinds())
        return _ui_tonePickCount();
    return _ui_tonePickStart(kind + 1);
}

uint8_t _ui_tonePickKind(uint16_t pos)
{
    if (pos >= TP_DCS_INV)
        return TP_KIND_DCS_INV;
    if (pos >= TP_DCS)
        return TP_KIND_DCS;
    if (pos >= TP_CTCSS)
        return TP_KIND_CTCSS;
    return TP_KIND_OFF;
}

uint16_t _ui_tonePickPos(bool enabled, uint8_t index, bool dcs, bool inv)
{
    if (!enabled)
        return 0;
#ifdef CONFIG_DCS
    if (dcs)
        return (inv ? TP_DCS_INV : TP_DCS) + index % DCS_CODE_NUM;
#else
    (void)dcs;
    (void)inv;
#endif
    return TP_CTCSS + index % CTCSS_FREQ_NUM;
}

void _ui_tonePickGet(uint16_t pos, bool *enabled, uint8_t *index, bool *dcs,
                     bool *inv)
{
    *enabled = pos != 0;
    *dcs = pos >= TP_DCS;
    *inv = pos >= TP_DCS_INV;
    if (pos == 0)
        *index = 0;
    else if (!*dcs)
        *index = (uint8_t)(pos - TP_CTCSS);
    else
        *index = (uint8_t)((pos - TP_DCS) % DCS_CODE_NUM);
}

int _ui_tonePickFind(uint8_t kind, const char *digits)
{
    size_t n = strlen(digits);
    char text[8];

    if ((n == 0) || (kind == TP_KIND_OFF))
        return -1;

    for (uint16_t p = _ui_tonePickStart(kind); p < _ui_tonePickEnd(kind);
         p++) {
        if (p < TP_DCS)
            sniprintf(text, sizeof(text), "%u",
                      ctcss_tone[p - TP_CTCSS] / 10);
#ifdef CONFIG_DCS
        else
            sniprintf(text, sizeof(text), "%03o",
                      dcs_code[(p - TP_DCS) % DCS_CODE_NUM]);
#endif
        if (strncmp(text, digits, n) == 0)
            return p;
    }
    return -1;
}

/** The name of a choice: Off, 88.5 Hz, D023 N */
static void _ui_tonePickName(uint16_t pos, char *name, size_t nlen)
{
    bool enabled, dcs, inv;
    uint8_t index;

    _ui_tonePickGet(pos, &enabled, &index, &dcs, &inv);
    if (!enabled) {
        sniprintf(name, nlen, "%s", currentLanguage->off);
        return;
    }
#ifdef CONFIG_DCS
    if (dcs) {
        sniprintf(name, nlen, "D%03o %c", dcs_code[index], inv ? 'I' : 'N');
        return;
    }
#endif
    uint16_t tone = ctcss_tone[index];
    sniprintf(name, nlen, "%u.%u Hz", tone / 10, tone % 10);
}

static const char *_ui_tonePickKindName(uint8_t kind)
{
    static const char *const names[] = { "Off", "CTCSS", "DCS", "DCS inv" };
    return names[kind % 4];
}

/** One row of the picker, selected or not, text on the right */
static void _ui_tonePickRow(point_t *pos, bool selected, const char *name,
                            const char *right, color_t side)
{
    color_t text = color_white;

    if (selected) {
        point_t r = { 0, (uint16_t)(pos->y - layout.menu_h + 3) };
        small_selected(r, layout.menu_h, color_white, true);
        text = color_black;
        side = color_black;
    }
    gfx_print(*pos, layout.menu_font, TEXT_ALIGN_LEFT, text, "%s", name);
    point_t at = { pos->x, (uint16_t)(pos->y - 1) };
    gfx_print(at, FONT_SIZE_6PT, TEXT_ALIGN_RIGHT, side, "%s", right);
    pos->y += layout.menu_h;
}

#ifdef CONFIG_UI_TALL
/** The kinds side by side, and the tones or codes of one as a wheel */
static void _ui_tallTonePick(const ui_state_t *ui_state, uint16_t inUse)
{
    static const color_t tab = { 32, 32, 32, 255 };
    const uint8_t kind = ui_state->tone_pick_kind;
    const uint8_t kinds = _ui_tonePickKinds();
    const bool list = ui_state->tone_pick_list;
    char name[16];

    gfx_clearScreen();
    if (list && ui_state->tone_pick_digits[0] != '\0')
        _ui_title(yellow_fab413, "Go to %s_", ui_state->tone_pick_digits);
    else
        _ui_title(color_white, ui_state->tone_pick_tx ? "TX tone" : "RX tone");

    int text = 0;
    for (uint8_t k = 0; k < kinds; k++)
        text += gfxFull_width(FULL_8PT, _ui_tonePickKindName(k));
    const int pad = (TALL_W - text) / (2 * kinds);
    int x = 0;
    gfxFull_rect(0, 38, TALL_W, 24, tab);
    for (uint8_t k = 0; k < kinds; k++) {
        const char *t = _ui_tonePickKindName(k);
        int w = gfxFull_width(FULL_8PT, t) + 2 * pad;
        if (k == kind)
            tall_box(x + 1, 40, (k + 1 == kinds ? TALL_W - x : w) - 2, 20, 4,
                     yellow_fab413);
        gfxFull_text(x + pad, 56, FULL_8PT, TEXT_ALIGN_LEFT,
                     k == kind ? color_black : tallMuted, t);
        x += w;
    }

    const uint16_t start = _ui_tonePickStart(kind);
    const uint16_t end = _ui_tonePickEnd(kind);
    uint16_t pos = ui_state->tone_pick_pos;
    if (!list)
        pos = (_ui_tonePickKind(inUse) == kind) ? inUse : start;
    static const int16_t rowY[] = { 92, 122, 167, 207, 236 };
    if (kind == TP_KIND_OFF) {
        gfxFull_text(TALL_W / 2, 167, FULL_16PT, TEXT_ALIGN_CENTER,
                     color_white, "No tone");
    } else {
        if (list)
            tall_selected(132, 46, false);
        for (int d = -2; d <= 2; d++) {
            int p = (int)pos + d;
            if (p < start || p >= end)
                continue;
            _ui_tonePickName((uint16_t)p, name, sizeof(name));
            enum fullFont f = (d == 0) ? FULL_18PT :
                              (d == -1 || d == 1) ? FULL_12PT : FULL_9PT;
            gfxFull_text(TALL_W / 2, rowY[d + 2], f, TEXT_ALIGN_CENTER,
                         (d == 0) ? (list ? color_black : color_white) :
                         (d == -1 || d == 1) ? tallMuted : tallOff, name);
        }
    }
    tall_rule(254);
    if (pos == inUse)
        gfxFull_text(TALL_LEFT, 281, FULL_8PT, TEXT_ALIGN_LEFT, yellow_fab413,
                     "In use");
    else if (kind == TP_KIND_CTCSS)
        gfxFull_text(TALL_LEFT, 281, FULL_8PT, TEXT_ALIGN_LEFT, tallMuted,
                     "Or type it: 670 is 67.0 Hz");
    else if (kind != TP_KIND_OFF)
        gfxFull_text(TALL_LEFT, 281, FULL_8PT, TEXT_ALIGN_LEFT, tallMuted,
                     "Or type the code");
    _ui_drawFooter(list || kind == TP_KIND_OFF ? "Set" : "Select", "Back");
}
#endif

void _ui_drawTonePick(ui_state_t *ui_state)
{
    static const color_t muted = { 150, 150, 150, 255 };
    const channel_t *ch = &last_state.channel;
    bool tx = ui_state->tone_pick_tx;
    uint16_t inUse = tx ? _ui_tonePickPos(ch->fm.txToneEn, ch->fm.txTone,
                                          ch->txDcs, ch->txDcsInv)
                        : _ui_tonePickPos(ch->fm.rxToneEn, ch->fm.rxTone,
                                          ch->rxDcs, ch->rxDcsInv);
#ifdef CONFIG_UI_TALL
    _ui_tallTonePick(ui_state, inUse);
    return;
#endif
    uint8_t kind = ui_state->tone_pick_kind;
    point_t pos = layout.line1_pos;
    char name[16];
    char right[16];

    gfx_clearScreen();

    if (!ui_state->tone_pick_list) {
        // The kinds, the one in use showing its tone
        _ui_title(color_white, tx ? "TX tone" : "RX tone");
        for (uint8_t k = 0; k < _ui_tonePickKinds(); k++) {
            uint16_t n = _ui_tonePickEnd(k) - _ui_tonePickStart(k);
            color_t side = muted;

            if (_ui_tonePickKind(inUse) == k) {
                if (k == TP_KIND_OFF)
                    sniprintf(right, sizeof(right), "in use");
                else
                    _ui_tonePickName(inUse, right, sizeof(right));
                side = yellow_fab413;
            } else if (k == TP_KIND_OFF) {
                right[0] = '\0';
            } else {
                sniprintf(right, sizeof(right), "%u %s", n,
                          (k == TP_KIND_CTCSS) ? "tones" : "codes");
            }
            _ui_tonePickRow(&pos, k == kind, _ui_tonePickKindName(k), right,
                            side);
        }
        return;
    }

    // The tones or codes of one kind
    uint16_t start = _ui_tonePickStart(kind);
    uint16_t count = _ui_tonePickEnd(kind) - start;
    uint16_t sel = ui_state->tone_pick_pos - start;
    uint16_t rows = (CONFIG_SCREEN_HEIGHT - 1 - pos.y) / layout.menu_h + 1;

    if (ui_state->tone_pick_digits[0] != '\0')
        _ui_title(yellow_fab413, "Go to %s_", ui_state->tone_pick_digits);
    else
        _ui_title(color_white, "%s %s", tx ? "TX" : "RX",
                  _ui_tonePickKindName(kind));

    // The selection in the middle, where it can be
    uint16_t first = (sel > rows / 2) ? sel - rows / 2 : 0;
    if (first + rows > count)
        first = (count > rows) ? count - rows : 0;

    for (uint16_t i = first; i < count && pos.y < CONFIG_SCREEN_HEIGHT;
         i++) {
        uint16_t p = start + i;
        _ui_tonePickName(p, name, sizeof(name));
        _ui_tonePickRow(&pos, i == sel, name, (p == inUse) ? "in use" : "",
                        yellow_fab413);
    }
}

#ifdef CONFIG_FAST_COPY
/*
 * Tone scan: the frequency and signal, then what it is doing or found, and
 * once green asks for it, what to set.
 */
#ifdef CONFIG_UI_TALL
void _ui_drawToneScan(ui_state_t *ui_state)
{
    static const char *const sets[] = { "TX and RX", "TX only", "RX only" };
    const struct toneScanResult *r = &ui_state->tone_scan_res;
    const int width = TALL_RIGHT - TALL_LEFT;
    char tone[24], more[32] = "", t[16];

    gfx_clearScreen();
    tall_title(color_white, "Tone scan");

    if (ui_state->tone_scan_why != NULL) {
        tall_wrap(60, FULL_9PT, 20, color_white, ui_state->tone_scan_why);
        tall_footer(NULL, "Back");
        return;
    }

    /* Where, and how strong */
    tall_freq(TALL_LEFT, 58, FULL_12PT, ui_state->tone_scan_hz, color_white);
    const bool heard = r->phase != TONE_SCAN_NO_SIGNAL && r->rssi > -127;
    if (heard) {
        snprintf(t, sizeof(t), "%d dBm", (int)r->rssi);
        gfxFull_text(TALL_RIGHT, 58, FULL_8PT, TEXT_ALIGN_RIGHT, tallMuted, t);
    }
    tall_meter(74, r->rssi, 0, heard ? tallGreen : tallMuted, heard);
    tall_rule(98);

    /* What was found, in words */
    const char *what = "No signal", *green = "Again", *red = "Leave";
    color_t colour = color_white;
    switch (r->phase) {
        case TONE_SCAN_WAITING:
            what = "Waiting";
            colour = tallMuted;
            snprintf(more, sizeof(more), "For a signal");
            green = NULL;
            red = "Stop";
            break;
        case TONE_SCAN_LISTENING:
            what = "Listening";
            colour = yellow_fab413;
            tall_progress(160, r->percent, yellow_fab413);
            green = NULL;
            red = "Stop";
            break;
        case TONE_SCAN_CTCSS: {
            const uint16_t c = ctcss_tone[r->index % CTCSS_FREQ_NUM];
            snprintf(tone, sizeof(tone), "CTCSS %u.%u", c / 10, c % 10);
            snprintf(more, sizeof(more), "Measured %u.%u Hz", r->tone / 10,
                     r->tone % 10);
            what = tone;
            colour = tallGreen;
            green = "Use it";
            break;
        }
        case TONE_SCAN_DCS: {
            const uint16_t code = dcs_code[r->index % DCS_CODE_NUM];
            const int alias = toneScan_dcsAlias(code);
            snprintf(tone, sizeof(tone), "DCS %03o N", code);
            if (alias >= 0)
                snprintf(more, sizeof(more), "Same as DCS %03o I",
                         (unsigned)alias);
            what = tone;
            colour = tallGreen;
            green = "Use it";
            break;
        }
        case TONE_SCAN_ODD:
            snprintf(tone, sizeof(tone), "%u.%u Hz", r->tone / 10,
                     r->tone % 10);
            snprintf(more, sizeof(more), "Not a standard tone");
            what = tone;
            colour = yellow_fab413;
            break;
        case TONE_SCAN_NO_TONE:
            what = "No tone";
            snprintf(more, sizeof(more), "Carrier squelch");
            break;
        default:
            break;
    }
    gfxFull_text(TALL_LEFT, 138, tall_largest(what, FULL_18PT, width),
                 TEXT_ALIGN_LEFT, colour, what);
    gfxFull_text(TALL_LEFT, 162, FULL_8PT, TEXT_ALIGN_LEFT, tallMuted, more);

    if (ui_state->tone_scan_choose) {
        /* Green asked for it: what to set */
        for (uint8_t i = 0; i < 3; i++) {
            const int y = 184 + i * 26;
            const bool sel = i == ui_state->tone_scan_sel;
            if (sel)
                tall_selected(y, 26, false);
            gfxFull_text(TALL_LEFT, y + 18, FULL_9PT, TEXT_ALIGN_LEFT,
                         sel ? color_black : color_white, sets[i]);
        }
        green = "Set it";
        red = "Back";
    }
    tall_footer(green, red);
}
#else
/** Green on a tone the tone scan found: what to set, as a list */
void _ui_drawToneScanSet(uint8_t sel, const char *tone)
{
    static const char *const sets[] = { "TX and RX", "TX only", "RX only" };
    point_t pos;
    uint16_t rowH;
    uint8_t fit;

    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color_white,
              "Set %s", tone);
    _ui_listRows(&pos, &rowH, &fit);
    for (uint8_t i = 0; i < 3; i++) {
        if (i == sel) {
            point_t box = { 0, (uint16_t)(pos.y - rowH + 3) };
            small_selected(box, rowH, color_white, true);
        }
        gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT,
                  (i == sel) ? color_black : color_white, "%s", sets[i]);
        pos.y += rowH;
    }
}
#endif
#endif

#ifdef CONFIG_SELFTEST
/*
 * Self test (Menu > Self test): parts, live figures, keys and registers,
 * one page each.
 */

#ifdef CONFIG_UI_TALL
/** A name, and a value on the right */
static void _ui_selfTestLine(int y, const char *name, color_t c,
                             const char *value)
{
    gfxFull_text(TALL_LEFT, y, FULL_9PT, TEXT_ALIGN_LEFT, color_white, name);
    gfxFull_text(TALL_RIGHT, y, FULL_9PT, TEXT_ALIGN_RIGHT, c, value);
}

static void _ui_drawSelfTestParts(ui_state_t *ui_state)
{
    static const color_t bad = { 255, 82, 82, 255 };
    ui_state->selftest_scroll = 0;
    for (int i = 0; i < ui_state->selftest_count && i < 10; i++) {
        const struct selftestItem *it = &ui_state->selftest_items[i];
        _ui_selfTestLine(54 + i * 24, it->name,
                         it->result == SELFTEST_PASS   ? tallGreen
                         : it->result == SELFTEST_FAIL ? bad
                                                       : tallMuted,
                         it->value);
    }
}

static void _ui_drawSelfTestLive(void)
{
    char t[24];
    const unsigned long s = (unsigned long)(getTick() / 1000);
    const unsigned mv = last_state.v_bat;

    snprintf(t, sizeof(t), "%ld dBm", (long)last_state.rssi);
    _ui_selfTestLine(54, "Signal", color_white, t);
    tall_meter(66, last_state.rssi, 0, tallGreen, true);
    snprintf(t, sizeof(t), "%u.%02u V, %u%%", mv / 1000, mv % 1000 / 10,
             last_state.charge);
    _ui_selfTestLine(106, "Battery", color_white, t);
    snprintf(t, sizeof(t), "%lu:%02lu:%02lu", s / 3600, s / 60 % 60, s % 60);
    _ui_selfTestLine(130, "On for", color_white, t);
}

static void _ui_drawSelfTestKeys(const ui_state_t *ui_state)
{
    static const struct {
        uint32_t key;
        const char *name;
        uint8_t row, col, of;
    } keys[] = {
        { KEY_ENTER, "Menu", 0, 0, 4 }, { KEY_F1, "A/B/C", 0, 1, 4 },
        { KEY_ESC, "V/M", 0, 2, 4 },    { KEY_ESC, "Back", 0, 3, 4 },
        { KEY_UP, "Up", 1, 0, 4 },      { KEY_DOWN, "Down", 1, 1, 4 },
        { KEY_LEFT, "Left", 1, 2, 4 },  { KEY_RIGHT, "Right", 1, 3, 4 },
        { KEY_1, "1", 2, 0, 3 },        { KEY_2, "2", 2, 1, 3 },
        { KEY_3, "3", 2, 2, 3 },        { KEY_4, "4", 3, 0, 3 },
        { KEY_5, "5", 3, 1, 3 },        { KEY_6, "6", 3, 2, 3 },
        { KEY_7, "7", 4, 0, 3 },        { KEY_8, "8", 4, 1, 3 },
        { KEY_9, "9", 4, 2, 3 },        { KEY_STAR, "*", 5, 0, 3 },
        { KEY_0, "0", 5, 1, 3 },        { KEY_HASH, "#", 5, 2, 3 },
        { KEY_MONI, "Side 1", 6, 0, 4 }, { KEY_F2, "Side 2", 6, 1, 4 },
        { KNOB_LEFT, "Knob -", 6, 2, 4 }, { KNOB_RIGHT, "Knob +", 6, 3, 4 },
    };
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        const int w = (TALL_RIGHT - TALL_LEFT + 4) / keys[i].of;
        const int x = TALL_LEFT + keys[i].col * w, y = 36 + keys[i].row * 34;
        const bool now = (ui_state->selftest_keys_last & keys[i].key) != 0;
        const bool seen = (ui_state->selftest_keys_seen & keys[i].key) != 0;
        tall_box(x, y, w - 4, 30, 4,
                     now ? yellow_fab413 : seen ? tallGreen : tallRule);
        gfxFull_text(x + (w - 4) / 2, y + 20, FULL_8PT, TEXT_ALIGN_CENTER,
                     (now || seen) ? color_black : color_white, keys[i].name);
    }
    gfxFull_text(TALL_W / 2, 290, FULL_8PT, TEXT_ALIGN_CENTER, tallMuted,
                 "Press every key");
}

static void _ui_drawSelfTestRegs(ui_state_t *ui_state)
{
    const unsigned rows = 15, total = 128;
    if (ui_state->selftest_scroll + rows > total)
        ui_state->selftest_scroll = total - rows;
    gfxFull_text(108, 46, FULL_8PT, TEXT_ALIGN_CENTER, tallMuted, "VHF chip");
    gfxFull_text(192, 46, FULL_8PT, TEXT_ALIGN_CENTER, tallMuted, "UHF chip");
    for (unsigned r = 0; r < rows; r++) {
        const unsigned n = ui_state->selftest_scroll + r;
        const int y = 63 + (int)r * 16;
        uint8_t addr;
        uint16_t value;
        char t[8];
        snprintf(t, sizeof(t), "%02X", n);
        gfxFull_text(TALL_LEFT, y, FULL_8PT, TEXT_ALIGN_LEFT, yellow_fab413,
                     t);
        for (unsigned chip = 0; chip < 2; chip++) {
            if (!selftest_reg((uint16_t)(n + chip * total), &addr, &value))
                continue;
            snprintf(t, sizeof(t), "%04X", value);
            gfxFull_text(108 + (int)chip * 84, y, FULL_8PT, TEXT_ALIGN_CENTER,
                         color_white, t);
        }
    }
}

void _ui_drawSelfTest(ui_state_t *ui_state)
{
    static const char *const names[] = { "Parts", "Live", "Keys",
                                         "Registers" };
    const uint8_t page = ui_state->selftest_page % SELFTEST_PAGES;
    char t[24];

    gfx_clearScreen();
    snprintf(t, sizeof(t), "%s %u/%u", names[page], page + 1, SELFTEST_PAGES);
    tall_title(color_white, t);
    tall_footer(page == SELFTEST_PAGE_PARTS ? "Again" : NULL,
                page == SELFTEST_PAGE_KEYS ? NULL : "Back");
    tall_footerCentre(page == SELFTEST_PAGE_KEYS ? "Hold # page, Back twice"
                                                 : "* # page");
    if (page == SELFTEST_PAGE_PARTS)
        _ui_drawSelfTestParts(ui_state);
    else if (page == SELFTEST_PAGE_LIVE)
        _ui_drawSelfTestLive();
    else if (page == SELFTEST_PAGE_KEYS)
        _ui_drawSelfTestKeys(ui_state);
    else
        _ui_drawSelfTestRegs(ui_state);
}
#else
static const color_t stMuted = { 150, 150, 150, 255 };
static const color_t stPass = { 60, 230, 90, 255 };
static const color_t stFail = { 240, 60, 50, 255 };
static const color_t stLast = { 255, 191, 0, 255 };

/* PTT is not a key of the keyboard: its own bit among the keys seen */
#define SELFTEST_PTT (1UL << 31)

static const struct {
    uint32_t key;
    const char *name;
} stKeys[] = {
    { KEY_ENTER, "Grn" },   { KEY_UP, "Up" },      { KEY_DOWN, "Dn" },
    { KEY_ESC, "Red" },   { KEY_1, "1" },        { KEY_2, "2" },
    { KEY_3, "3" },        { KEY_4, "4" },        { KEY_5, "5" },
    { KEY_6, "6" },        { KEY_7, "7" },        { KEY_8, "8" },
    { KEY_9, "9" },        { KEY_STAR, "*" },     { KEY_0, "0" },
    { KEY_HASH, "#" },     { SELFTEST_PTT, "PTT" }, { KEY_MONI, "Side" },
    { KEY_F1, "P1" },      { KEY_F2, "P2" },
};

/* Keys per row of the keys page: the arrows, the keypad, the side */
static const uint8_t stKeyRows[] = { 4, 3, 3, 3, 3, 4 };

static const char *const stPageNames[] = { "Parts", "Live", "Keys",
                                           "Registers" };

/** A line of the self test: a name on the left, a value on the right */
static void _ui_selfTestLine(point_t pos, const char *name, color_t vc,
                             const char *value)
{
    gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT, color_white, "%s",
              name);
    /* Too wide for the row beside the name: the value smaller */
    fontSize_t vf = layout.menu_font;
    if (gfx_getTextWidth(vf, name) + gfx_getTextWidth(vf, value) + 6
        > CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad)
        vf = FONT_SIZE_6PT;
    gfx_print(pos, vf, TEXT_ALIGN_RIGHT, vc, "%s", value);
}

/** Lines that fit below the title */
static uint16_t _ui_selfTestRows(uint16_t rowH)
{
    return (CONFIG_SCREEN_HEIGHT - layout.line1_pos.y + rowH - 9) / rowH;
}

static void _ui_drawSelfTestParts(ui_state_t *ui_state, point_t pos)
{
    uint16_t rows = _ui_selfTestRows(layout.menu_h);
    uint8_t count = ui_state->selftest_count;

    if (count == 0) {
        gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                  stMuted, "No checks here");
        return;
    }
    if (ui_state->selftest_scroll + rows > count)
        ui_state->selftest_scroll = (count > rows) ? count - rows : 0;

    for (uint16_t i = ui_state->selftest_scroll; i < count && rows > 0;
         i++, rows--) {
        const struct selftestItem *it = &ui_state->selftest_items[i];
        color_t c = (it->result == SELFTEST_PASS)   ? stPass
                  : (it->result == SELFTEST_FAIL) ? stFail
                                                  : color_white;
        _ui_selfTestLine(pos, it->name, c, it->value);
        pos.y += layout.menu_h;
    }
}

static void _ui_drawSelfTestLive(ui_state_t *ui_state, point_t pos)
{
    char v[24];
    uint32_t s = (uint32_t)(getTick() / 1000);
    uint16_t mv = last_state.v_bat;

    (void)ui_state;

    snprintf(v, sizeof(v), "%ld dBm", (long)last_state.rssi);
    _ui_selfTestLine(pos, "Signal", color_white, v);
    pos.y += layout.menu_h;

    snprintf(v, sizeof(v), "%u.%02u V %u%%", mv / 1000, mv % 1000 / 10,
             last_state.charge);
    _ui_selfTestLine(pos, "Battery", color_white, v);
    pos.y += layout.menu_h;

    snprintf(v, sizeof(v), "%u", platform_getMicLevel());
    _ui_selfTestLine(pos, "Mic level", color_white, v);
    pos.y += layout.menu_h;

    bool ptt = platform_getPttStatus();
    _ui_selfTestLine(pos, "PTT", ptt ? stLast : color_white,
                     ptt ? "pressed" : "up");
    pos.y += layout.menu_h;

    snprintf(v, sizeof(v), "%lu:%02lu:%02lu", (unsigned long)(s / 3600),
             (unsigned long)(s / 60 % 60), (unsigned long)(s % 60));
    _ui_selfTestLine(pos, "Uptime", color_white, v);
}

static void _ui_drawSelfTestKeys(ui_state_t *ui_state, point_t pos)
{
    const uint16_t rowH = 14;
    const uint16_t pad = layout.horizontal_pad;
    const uint16_t width = CONFIG_SCREEN_WIDTH - 2 * pad;
    uint32_t seen = ui_state->selftest_keys_seen;
    uint32_t last = ui_state->selftest_keys_last;
    unsigned k = 0;
    char lastText[32] = "";

    if (platform_getPttStatus()) {
        seen |= SELFTEST_PTT;
        last = SELFTEST_PTT;
        ui_state->selftest_keys_seen = seen;
    }

    pos.y -= layout.menu_h - 3;
    for (unsigned r = 0; r < sizeof(stKeyRows); r++) {
        uint16_t n = stKeyRows[r];
        uint16_t w = width / n;
        for (unsigned c = 0; c < n; c++, k++) {
            uint32_t key = stKeys[k].key;
            bool on = (seen & key) != 0;
            bool now = (last & key) != 0;
            point_t box = { (uint16_t)(pad + c * w), pos.y };
            color_t fill = now ? stLast : stPass;

            if (on)
                gfx_drawRect(box, w - 2, rowH - 2, fill, true);
            else
                gfx_drawRect(box, w - 2, rowH - 2, stMuted, false);
            point_t t = { box.x, (uint16_t)(box.y + rowH - 4) };
            // Centred in the box: print centred on a box-wide line
            uint16_t tw = (uint16_t)(strlen(stKeys[k].name) * 5);
            t.x = (uint16_t)(box.x + ((w - 2 > tw) ? (w - 2 - tw) / 2 : 0));
            gfx_print(t, FONT_SIZE_6PT, TEXT_ALIGN_LEFT,
                      on ? color_black : color_white, "%s", stKeys[k].name);
            if (now && lastText[0] == '\0')
                snprintf(lastText, sizeof(lastText), "%s%s",
                         stKeys[k].name,
                         ui_state->selftest_keys_long ? " long" : "");
        }
        pos.y += rowH;
    }

    point_t foot = { 0, (uint16_t)(CONFIG_SCREEN_HEIGHT - 2) };
    if (lastText[0] != '\0')
        gfx_print(foot, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, stLast,
                  "Last: %s", lastText);
    else if (last != 0)
        gfx_print(foot, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, stLast,
                  "Last: 0x%08lx", (unsigned long)last);
    else
        gfx_print(foot, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, stMuted,
                  "Press each key. Red twice to leave");
}

static void _ui_drawSelfTestRegs(ui_state_t *ui_state, point_t pos)
{
    const uint16_t rowH = 9;
    const uint16_t pad = layout.horizontal_pad;
    uint16_t rows = _ui_selfTestRows(rowH);
    uint16_t total = 0;
    uint8_t addr;
    uint16_t value;

    while (selftest_reg(total, &addr, NULL))
        total++;
    if (total == 0) {
        gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                  stMuted, "No registers");
        return;
    }

    // Two registers a line
    uint16_t lines = (total + 1) / 2;
    if (ui_state->selftest_scroll + rows > lines)
        ui_state->selftest_scroll = (lines > rows) ? lines - rows : 0;

    pos.y -= layout.menu_h - rowH;
    for (uint16_t l = ui_state->selftest_scroll; l < lines && rows > 0;
         l++, rows--) {
        for (uint16_t c = 0; c < 2; c++) {
            uint16_t n = l * 2 + c;
            if (!selftest_reg(n, &addr, &value))
                break;
            point_t at = { (uint16_t)(pad + c * CONFIG_SCREEN_WIDTH / 2),
                           pos.y };
            gfx_print(at, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, stMuted, "%02X",
                      addr);
            at.x += 18;
            gfx_print(at, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, color_white,
                      "%04X", value);
        }
        pos.y += rowH;
    }
}

void _ui_drawSelfTest(ui_state_t *ui_state)
{
    uint8_t page = ui_state->selftest_page % SELFTEST_PAGES;
    point_t pos = { layout.horizontal_pad, layout.line1_pos.y };

    gfx_clearScreen();
    _ui_title(color_white,
              "%s %u/%u", stPageNames[page], page + 1, SELFTEST_PAGES);

    switch (page) {
        case SELFTEST_PAGE_PARTS:
            _ui_drawSelfTestParts(ui_state, pos);
            break;
        case SELFTEST_PAGE_LIVE:
            _ui_drawSelfTestLive(ui_state, pos);
            break;
        case SELFTEST_PAGE_KEYS:
            _ui_drawSelfTestKeys(ui_state, pos);
            break;
        default:
            _ui_drawSelfTestRegs(ui_state, pos);
            break;
    }
}
#endif
#endif

int _ui_getFMEntryName(char* buf, uint8_t max_len, uint8_t index)
{
    if (index >= settings_fm_num)
        return -1;

    sniprintf(buf, max_len, "%s", settings_fm_items[index]);
    return 0;
}

int _ui_getFMValueName(char* buf, uint8_t max_len, uint8_t index)
{
    if (index >= settings_fm_num)
        return -1;

    const channel_t *ch = &last_state.channel;

    switch (index) {
        case FM_SQUELCH: {
            // Opens above -127 + level * 66 / 15 dBm (OpMode_FM)
            uint8_t level = last_state.settings.sqlLevel;
            if (level == 0)
                sniprintf(buf, max_len, "%s", currentLanguage->off);
            else
                sniprintf(buf, max_len, "%d dBm", -127 + level * 66 / 15);
            break;
        }

        case FM_WIDTH:
            sniprintf(buf, max_len, "%s",
                      ch->am ? "AM" : (ch->bandwidth == BW_12_5) ? "12.5 kHz"
                                                                 : "25 kHz");
            break;

        case FM_POWER:
            _ui_powerText(buf, max_len, ch->power, " W");
            break;

        case FM_TONE_MODE:
            sniprintf(buf, max_len, "%s",
                      _ui_getToneEnabledString(ch->fm.txToneEn,
                                               ch->fm.rxToneEn, false));
            break;

#ifdef CONFIG_DTMF
        case FM_TX_HASH:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.txHash1750 ? "1750 Hz" : "DTMF #");
            break;
#endif
#ifdef CONFIG_TETRA_CALLREC
        case FM_SAVE_CALLS:
            sniprintf(buf, max_len, "%s",
                      (last_state.settings.saveModes & (1u << OPMODE_FM)) ?
                          currentLanguage->on : currentLanguage->off);
            break;
#endif

#ifdef CONFIG_FAST_COPY
        case FM_TONE_SCAN:
            sniprintf(buf, max_len, ">");
            break;
#endif

        case FM_TX_TONE:
        case FM_RX_TONE: {
            // Off unless tone mode sends (TX) or waits for (RX) a tone
            if (index == FM_TX_TONE && !ch->fm.txToneEn)
                sniprintf(buf, max_len, "%s", currentLanguage->off);
            else if (index == FM_RX_TONE && !ch->fm.rxToneEn)
                sniprintf(buf, max_len, "%s", currentLanguage->off);
            else if (index == FM_TX_TONE)
                _ui_toneName(buf, max_len, ch->fm.txTone, ch->txDcs,
                             ch->txDcsInv);
            else
                _ui_toneName(buf, max_len, ch->fm.rxTone, ch->rxDcs,
                             ch->rxDcsInv);
            break;
        }
    }

    return 0;
}

/**
 * Where the cursor of a text typed on the keypad goes, and how. While the
 * key's letters still cycle (pressing it again changes the letter) it blinks
 * in yellow under that letter; once that time is over it stays, in white,
 * where the next letter goes: the same key again then starts a new letter.
 *
 * @param line: the text, copied (cut to fit).
 * @param at: the index of the letter the cursor is under.
 * @param col: its colour.
 * @return false in the blink's dark half: no cursor now.
 */
static bool _ui_typingSpot(const ui_state_t *ui_state, const char *buf,
                           char line[64], size_t *at, color_t *col)
{
    static const color_t cycleCol = { 255, 214, 90, 255 };
    const long long now = getTick();
    const bool typed = (ui_state->last_keypress != 0);
    const bool cycling = typed && ((now - ui_state->last_keypress)
                                   < input_longPressTimeout);
    if (cycling && ((now / 150) & 1))
        return false;
    snprintf(line, 64, "%s", buf);
    size_t len = strlen(line);
    *at = ui_state->input_position + ((typed && !cycling) ? 1 : 0);
    if (*at > len)
        *at = len;
    *col = cycling ? cycleCol : color_white;
    return true;
}

/** The underline itself: under the letter at x, of the given width */
static void _ui_typingBar(uint16_t x, uint16_t baseline, uint16_t w,
                          color_t col)
{
    gfx_drawRect((point_t){ x, (uint16_t)(baseline + 2) },
                 (w > 2) ? w - 1 : 2, 2, col, true);
}

void ui_drawTypingCursorLine(const ui_state_t *ui_state, fontSize_t font,
                             const char *lead, const char *buf,
                             uint16_t baseline)
{
    char line[64];
    size_t at;
    color_t col;
    if (!_ui_typingSpot(ui_state, buf, line, &at, &col))
        return;
    size_t len = strlen(line);
    char whole[80], before[80];
    snprintf(whole, sizeof(whole), "%s%s", lead, line);
    snprintf(before, sizeof(before), "%s%.*s", lead, (int)at, line);
    char here[2] = { (at < len) ? line[at] : 'M', '\0' };
    uint16_t x = (uint16_t)((CONFIG_SCREEN_WIDTH
                             - gfx_getTextWidth(font, whole)) / 2
                            + gfx_getTextWidth(font, before));
    _ui_typingBar(x, baseline, gfx_getTextWidth(font, here), col);
}

void ui_drawTypingCursorBox(const ui_state_t *ui_state, fontSize_t font,
                            const char *buf, point_t start, uint16_t max_x,
                            int16_t clip_top, int16_t clip_bot)
{
    char line[64];
    size_t at;
    color_t col;
    if (!_ui_typingSpot(ui_state, buf, line, &at, &col))
        return;
    /* The text up to the cursor and one letter for it, wrapped as drawn:
     * the line it ends on, and the first letter of that line */
    char t[66];
    snprintf(t, sizeof(t), "%.*s%c", (int)at, line,
             (at < strlen(line)) ? line[at] : 'M');
    uint16_t lineY = gfx_measureText(font, t, start.x, max_x, at + 1);
    uint16_t firstY = gfx_measureText(font, t, start.x, max_x, 1);
    size_t first = at;
    while (first > 0
           && gfx_measureText(font, t, start.x, max_x, first) == lineY)
        first--;
    if (gfx_measureText(font, t, start.x, max_x, first + 1) != lineY)
        first++;
    char before[66];
    snprintf(before, sizeof(before), "%.*s", (int)(at - first), t + first);
    char here[2] = { t[at], '\0' };
    int16_t baseline = start.y + (int16_t)(lineY - firstY);
    if (baseline < clip_top || baseline + 4 > clip_bot)
        return;
    _ui_typingBar((uint16_t)(start.x + gfx_getTextWidth(font, before)),
                  (uint16_t)baseline, gfx_getTextWidth(font, here), col);
}

/**
 * The cursor of a text typed on the keypad, one line centred as
 * gfx_printLine(1, 1, top_h, bottom, ...) draws it.
 */
static void _ui_drawTypingCursor(const ui_state_t *ui_state, fontSize_t font,
                                 const char *buf)
{
    const uint8_t fontH = gfx_getFontHeight(font);
    const int16_t top = layout.top_h;
    const int16_t bottom = CONFIG_SCREEN_HEIGHT - layout.bottom_h;
    ui_drawTypingCursorLine(ui_state, font, "", buf,
                            (uint16_t)(top + (bottom - top - fontH) / 2
                                       + fontH));
}

#ifdef CONFIG_MEMCH_MENU
/* Set by _ui_drawSettingsMemory() for the entry functions below */
static const ui_state_t *memUi;

/** A mode's name, as Menu > Channel edit shows it */
static const char *_ui_memModeName(uint8_t mode)
{
    switch (mode) {
        case OPMODE_FM:
            return "FM";
        case OPMODE_DMR:
            return "DMR";
        case OPMODE_M17:
            return "M17";
        case OPMODE_TETRA:
            return "TETRA";
        case OPMODE_NXDN:
            return "NXDN";
        case OPMODE_P25:
            return "P25";
        case OPMODE_DPMR:
            return "dPMR";
        default:
            return "?";
    }
}

/** A frequency with five decimals: 446.00625 */
static void _ui_memFreq(char *buf, uint8_t max_len, freq_t hz)
{
    sniprintf(buf, max_len, "%lu.%05lu", (unsigned long)(hz / 1000000),
              (unsigned long)(hz % 1000000 / 10));
}

uint8_t _ui_memFormRows(const channel_t *ch, uint8_t *out)
{
    uint8_t n = 0;
    uint8_t mode = ch->mode;
    bool tx = (mode == OPMODE_FM) || (mode == OPMODE_DMR)
           || (mode == OPMODE_NXDN) || (mode == OPMODE_M17);
#ifdef CONFIG_DPMR_TX
    tx = tx || (mode == OPMODE_DPMR);
#endif

    out[n++] = MF_NAME;
    out[n++] = MF_MODE;
    out[n++] = MF_RX;
    if (tx)
        out[n++] = MF_TX;
    if (mode == OPMODE_FM)
        out[n++] = MF_WIDTH;
    if (tx)
        out[n++] = MF_POWER;
    if (mode == OPMODE_FM) {
        out[n++] = MF_RX_TONE;
        out[n++] = MF_TX_TONE;
    }
    if (mode == OPMODE_NXDN)
        out[n++] = MF_RATE;
    if ((mode == OPMODE_DMR) || (mode == OPMODE_NXDN)) {
        out[n++] = MF_RX_CODE;
        out[n++] = MF_TX_CODE;
        out[n++] = MF_TX_TG;
    }
    if ((mode == OPMODE_M17) || (mode == OPMODE_DPMR))
        out[n++] = MF_RX_CODE;
#ifdef CONFIG_DPMR_TX
    if (mode == OPMODE_DPMR) {
        out[n++] = MF_TX_CODE;
        out[n++] = MF_TX_TG;
    }
#endif
    if (tx)
        out[n++] = MF_RX_ONLY;
#ifdef CONFIG_MEMZONE
    out[n++] = MF_ZONES;
#endif
#ifdef CONFIG_PLACES
    out[n++] = MF_PLACE;
#endif
    out[n++] = MF_SAVE;
    return n;
}

/** A slot of the list: "#5 Home" (#, not M: that is M17's letter) */
static int _ui_getMemorySlotName(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= MEMCH_SLOTS)
        return -1;
    channel_t ch;
    if (memch_read(index, &ch))
        sniprintf(buf, max_len, "#%u %s", index + 1, ch.name);
    else
        sniprintf(buf, max_len, "#%u empty", index + 1);
    return 0;
}

/** Its frequency on the right, after the mode's letter if not FM */
static int _ui_getMemorySlotFreq(char *buf, uint8_t max_len, uint8_t index)
{
    if (index >= MEMCH_SLOTS)
        return -1;
    channel_t ch;
    buf[0] = '\0';
    if (memch_read(index, &ch)) {
        char tag[3] = { 0 };
        if (ch.mode != OPMODE_FM) {
            tag[0] = _ui_memModeName(ch.mode)[0];
            tag[1] = ' ';
        }
        sniprintf(buf, max_len, "%s%lu.%03lu", tag,
                  (unsigned long)(ch.rx_frequency / 1000000),
                  (unsigned long)(ch.rx_frequency % 1000000 / 1000));
    }
    return 0;
}

/** The actions of the slot selected: New and Save for an empty one */
static int _ui_getMemoryActionName(char *buf, uint8_t max_len, uint8_t index)
{
    bool used = memch_used(memUi->mem_slot);
    if (index >= (used ? settings_memory_num : 2))
        return -1;
    if (!used) {
        sniprintf(buf, max_len, "%s",
                  (index == 0) ? "New channel" : "Save current here");
        return 0;
    }
    if (index == MEM_SAVE)
        sniprintf(buf, max_len, "Replace with current");
    else if (index == MEM_DELETE && memUi->mem_delete_armed)
        sniprintf(buf, max_len, "Green again: delete");
    else
        sniprintf(buf, max_len, "%s", settings_memory_items[index]);
    return 0;
}

/** A row of the form: its name on the left */
static int _ui_getMemFormName(char *buf, uint8_t max_len, uint8_t index)
{
    uint8_t rows[MF_NUM];
    uint8_t n = _ui_memFormRows(&memUi->mem_ch, rows);
    if (index >= n)
        return -1;
    uint8_t mode = memUi->mem_ch.mode;
    const char *name = "";
    switch (rows[index]) {
        case MF_NAME:
            name = "Name";
            break;
        case MF_MODE:
            name = "Mode";
            break;
        case MF_RX:
            name = "RX";
            break;
        case MF_TX:
            name = "TX";
            break;
        case MF_WIDTH:
            name = "Width";
            break;
        case MF_POWER:
            name = "Power";
            break;
        case MF_RX_TONE:
            name = "RX tone";
            break;
        case MF_TX_TONE:
            name = "TX tone";
            break;
        case MF_RX_CODE:
            name = (mode == OPMODE_DMR)  ? "Colour code"
                 : (mode == OPMODE_NXDN) ? "RAN"
                 : (mode == OPMODE_DPMR) ? "Channel code"
                                         : "CAN";
            break;
        case MF_TX_CODE:
            name = (mode == OPMODE_DMR)  ? "TX colour code"
                 : (mode == OPMODE_DPMR) ? "TX code"
                                         : "TX RAN";
            break;
        case MF_TX_TG:
            name = (mode == OPMODE_DPMR) ? "Called ID" : "TX talkgroup";
            break;
        case MF_RATE:
            name = "Rate";
            break;
        case MF_RX_ONLY:
            name = "RX only";
            break;
        case MF_ZONES:
            name = "Zones";
            break;
        case MF_PLACE:
            name = "Set position here";
            break;
        case MF_SAVE:
            sniprintf(buf, max_len, "Save to #%u", memUi->mem_slot + 1);
            return 0;
    }
    sniprintf(buf, max_len, "%s", name);
    return 0;
}

/** A row of the form: its value on the right; a number being typed */
static int _ui_getMemFormValue(char *buf, uint8_t max_len, uint8_t index)
{
    uint8_t rows[MF_NUM];
    uint8_t n = _ui_memFormRows(&memUi->mem_ch, rows);
    if (index >= n)
        return -1;
    const channel_t *ch = &memUi->mem_ch;
    const struct memchCodes *c = &memUi->mem_codes;
    uint8_t row = rows[index];
    buf[0] = '\0';

    if ((memUi->mem_typing != 0) && (memUi->mem_typing == row)) {
        const char *d = memUi->mem_digits;
        if (row == MF_TX_TG) {
            sniprintf(buf, max_len, "%s_", d);
        } else {
            // Three digits, the point, the rest: 446.006_
            size_t len = strlen(d);
            if (len <= 3)
                sniprintf(buf, max_len, "%s_", d);
            else
                sniprintf(buf, max_len, "%.3s.%s_", d, d + 3);
        }
        return 0;
    }

    switch (row) {
        case MF_NAME:
            sniprintf(buf, max_len, "%s", ch->name[0] ? ch->name : "-");
            break;
        case MF_MODE:
            sniprintf(buf, max_len, "%s", _ui_memModeName(ch->mode));
            break;
        case MF_RX:
            _ui_memFreq(buf, max_len, ch->rx_frequency);
            break;
        case MF_TX:
            _ui_memFreq(buf, max_len, ch->tx_frequency);
            break;
        case MF_WIDTH:
            sniprintf(buf, max_len, "%s",
                      ch->am ? "AM" : (ch->bandwidth == BW_25) ? "25 kHz"
                                                               : "12.5 kHz");
            break;
        case MF_POWER:
#ifdef CONFIG_POWER_LEVELS
            _ui_powerText(buf, max_len, ch->power, "");
            break;
#endif
            sniprintf(buf, max_len, "%lu.%lu W",
                      (unsigned long)(ch->power / 1000),
                      (unsigned long)(ch->power % 1000 / 100));
            break;
        case MF_RX_TONE:
            if (!ch->fm.rxToneEn)
                sniprintf(buf, max_len, "%s", currentLanguage->off);
            else
                _ui_toneName(buf, max_len, ch->fm.rxTone, ch->rxDcs,
                             ch->rxDcsInv);
            break;
        case MF_TX_TONE:
            if (!ch->fm.txToneEn)
                sniprintf(buf, max_len, "%s", currentLanguage->off);
            else
                _ui_toneName(buf, max_len, ch->fm.txTone, ch->txDcs,
                             ch->txDcsInv);
            break;
        case MF_RX_CODE: {
            uint8_t rx = (ch->mode == OPMODE_NXDN)
                       ? (uint8_t)(c->rx & ~MEMCH_NXDN96) : c->rx;
            if (rx == 0)
                sniprintf(buf, max_len, "%s",
                          (ch->mode == OPMODE_M17) ? "Keep" : "Any");
            else
                sniprintf(buf, max_len, "%u", rx - 1);
            break;
        }
        case MF_RATE:
            sniprintf(buf, max_len, "%s",
                      (c->rx & MEMCH_NXDN96) ? "NXDN96" : "NXDN48");
            break;
        case MF_TX_CODE:
            if (c->tx == 0)
                sniprintf(buf, max_len, "%s",
                          (ch->mode == OPMODE_DPMR) ? "Auto" : "Default");
            else
                sniprintf(buf, max_len, "%u", c->tx - 1);
            break;
        case MF_TX_TG:
            if (c->txTg == 0)
                sniprintf(buf, max_len, "Default");
#ifdef CONFIG_DPMR_TX
            else if (ch->mode == OPMODE_DPMR) {
                char id[DPMR_ID_TEXT];
                dpmr_idText(c->txTg, id);
                sniprintf(buf, max_len, "%s", id);
            }
#endif
            else
                sniprintf(buf, max_len, "%lu", (unsigned long)c->txTg);
            break;
        case MF_RX_ONLY:
            sniprintf(buf, max_len, "%s", ch->rx_only ? "Yes" : "No");
            break;
#ifdef CONFIG_MEMZONE
        case MF_ZONES: {
            /* The first by its name, how many more */
            const uint32_t in = memUi->zones.ofSlot;
            const int more = __builtin_popcountl(in) - 1;
            const char *first =
                in != 0 ? memzone_name((uint8_t)__builtin_ctzl(in)) : NULL;
            if (first == NULL)
                sniprintf(buf, max_len, "None");
            else if (more > 0)
                sniprintf(buf, max_len, "%s +%d", first, more);
            else
                sniprintf(buf, max_len, "%s", first);
            break;
        }
#endif
#ifdef CONFIG_PLACES
        case MF_PLACE: {
            channel_t saved;
            struct place at;
            const bool set =
                memch_read(memUi->mem_slot, &saved)
                && places_get(memUi->mem_slot, saved.rx_frequency, &at);
            sniprintf(buf, max_len, "%s", set ? "Set" : "None");
            break;
        }
#endif
        default:
            break;
    }
    return 0;
}

#ifdef CONFIG_MEMZONE
/* Menu > Zones */

/** In the list of zones: one of the channel list's, -1 if not. They are after
 * the radio's own and New zone, which is there while there is room for one */
static int _ui_zoneOfList(uint8_t index)
{
    const uint8_t n = memzone_count();
    const uint8_t rows = (uint8_t)(n < MEMZONE_MAX ? n + 1 : n);
    return (index >= rows && memUi->zones.page == ZP_LIST) ? index - rows + n
                                                           : -1;
}

static int _ui_getZoneName(char *buf, uint8_t max_len, uint8_t index)
{
    const uint8_t n = memzone_count();
    const int listed = _ui_zoneOfList(index);
    if (listed < 0 ? index > n || index >= MEMZONE_MAX
                   : (size_t)listed >= chlist_zoneCount())
        return -1;
    const char *name = listed >= 0 ? chlist_zoneName((size_t)listed)
                     : index < n   ? memzone_name(index)
                                   : "New zone";
    sniprintf(buf, max_len, "%s", name != NULL ? name : "?");
    return 0;
}

static int _ui_getZoneSize(char *buf, uint8_t max_len, uint8_t index)
{
    buf[0] = '\0';
    const int listed = _ui_zoneOfList(index);
    if (index < memzone_count() || listed >= 0)
        sniprintf(buf, max_len, "%u ch",
                  (unsigned)chlist_zoneSize(listed >= 0 ? (size_t)listed
                                                        : index));
    return 0;
}

static int _ui_getZoneOfSlot(char *buf, uint8_t max_len, uint8_t index)
{
    buf[0] = '\0';
    if (index < memzone_count())
        sniprintf(buf, max_len, "%s",
                  (memUi->zones.ofSlot >> index) & 1 ? "Yes" : "-");
    return 0;
}

static int _ui_getZoneAction(char *buf, uint8_t max_len, uint8_t index)
{
    static const char *const names[ZA_NUM] = { "Go to it", "Pick its channels",
                                               "Rename", "Delete" };
    if (index >= ZA_NUM)
        return -1;
    sniprintf(buf, max_len, "%s",
              index == ZA_DELETE && memUi->zones.armed ? "Green again: delete"
                                                       : names[index]);
    return 0;
}

static int _ui_getZoneChannel(char *buf, uint8_t max_len, uint8_t index)
{
    channel_t ch;
    const int slot = memch_nth(index);
    if (slot < 0 || !memch_read((uint16_t)slot, &ch))
        return -1;
    sniprintf(buf, max_len, "%s", ch.name);
    return 0;
}

static int _ui_getZoneHas(char *buf, uint8_t max_len, uint8_t index)
{
    const int slot = memch_nth(index);
    sniprintf(buf, max_len, "%s",
              slot >= 0 && memzone_bit(&memUi->zones.in, (uint16_t)slot)
                  ? "Yes" : "-");
    return 0;
}

/** A text being typed, in a box, as the M17 callsign */
static void _ui_drawTypedName(ui_state_t *ui_state)
{
    const uint16_t w = CONFIG_SCREEN_WIDTH - layout.horizontal_pad * 2;
    const uint16_t h =
        (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h)) / 2;
    const point_t at = { (CONFIG_SCREEN_WIDTH - w) / 2,
                         (CONFIG_SCREEN_HEIGHT - h) / 2 };
    _ui_typeBox(at, w, h);
    gfx_printLine(1, 1, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                  layout.horizontal_pad, layout.menu_font, TEXT_ALIGN_CENTER,
                  color_white, ui_state->new_name);
    _ui_drawTypingCursor(ui_state, layout.menu_font, ui_state->new_name);
    static const color_t grey = { 150, 150, 150, 255 };
    const point_t hint = { layout.horizontal_pad, (uint16_t)(at.y + h + 16) };
    gfx_print(hint, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, grey, "Arrows: delete");
    _ui_drawFooter("Save", "Cancel");
}

void _ui_drawZones(ui_state_t *ui_state)
{
    gfx_clearScreen();
    memUi = ui_state;
    const uint8_t zone = ui_state->zones.zone;
    const char *name = memzone_name(zone);

    if (ui_state->zones.status != NULL
        && ui_state->zones.page != ZP_NAME)
        _ui_title(yellow_fab413, "%s", ui_state->zones.status);
    else if (ui_state->zones.page == ZP_NAME)
        _ui_title(color_white, ui_state->zones.fresh ? "Name the zone"
                                                     : "Rename zone");
    else if (ui_state->zones.page == ZP_LIST)
        _ui_title(color_white, "Zones");
    else if (ui_state->zones.page == ZP_OF_SLOT)
        _ui_title(color_white, "Zones of #%u", ui_state->mem_slot + 1);
    else
        _ui_title(color_white, "%s", name != NULL ? name : "Zone");

    switch (ui_state->zones.page) {
        case ZP_ACTIONS:
            _ui_drawMenuList(ui_state->zones.action, _ui_getZoneAction);
            break;
        case ZP_CHANNELS:
            _ui_drawMenuListValue(ui_state, ui_state->zones.channel,
                                  _ui_getZoneChannel, _ui_getZoneHas);
            _ui_drawFooter("Yes / no", "Save");
            break;
        case ZP_OF_SLOT:
            _ui_drawMenuListValue(ui_state, zone, _ui_getZoneName,
                                  _ui_getZoneOfSlot);
            break;
        case ZP_NAME:
            _ui_drawTypedName(ui_state);
            break;
        default:
            _ui_drawMenuListValue(ui_state, zone, _ui_getZoneName,
                                  _ui_getZoneSize);
            break;
    }
}
#endif


void _ui_drawSettingsMemory(ui_state_t *ui_state)
{
    gfx_clearScreen();
    memUi = ui_state;

    if (ui_state->mem_naming) {
        // The name being typed, in a box, as the M17 callsign
        _ui_title(color_white, "Name of #%u", ui_state->mem_slot + 1);
        uint16_t rect_width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
        uint16_t rect_height = (CONFIG_SCREEN_HEIGHT
                                - (layout.top_h + layout.bottom_h)) / 2;
        point_t rect_origin = { (CONFIG_SCREEN_WIDTH - rect_width) / 2,
                                (CONFIG_SCREEN_HEIGHT - rect_height) / 2 };
        _ui_typeBox(rect_origin, rect_width, rect_height);
        gfx_printLine(1, 1, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.menu_font,
                      TEXT_ALIGN_CENTER, color_white, ui_state->new_name);
        _ui_drawTypingCursor(ui_state, layout.menu_font, ui_state->new_name);
        /* How to type: any arrow is the backspace */
        static const color_t hintGrey = { 150, 150, 150, 255 };
        point_t hint = { layout.horizontal_pad,
                         (uint16_t)(rect_origin.y + rect_height + 16) };
        gfx_print(hint, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, hintGrey,
                  "Arrows: delete");
#ifdef CONFIG_UI_TALL
        _ui_drawFooter("Save", "Cancel");
#else
        hint.y += 14;
        gfx_print(hint, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, hintGrey,
                  "OK: save  Back: cancel");
#endif
        return;
    }

    if (ui_state->mem_form) {
        // The slot's form; a problem with the number typed in the title
        if (ui_state->mem_status != NULL)
            _ui_title(yellow_fab413, "%s", ui_state->mem_status);
        else if (ui_state->mem_typing != 0)
            _ui_title(yellow_fab413, "Type, green keeps");
        else
            _ui_title(color_white, "%s #%u",
                      memch_used(ui_state->mem_slot) ? "Edit" : "New",
                      ui_state->mem_slot + 1);
        _ui_drawMenuListValue(ui_state, ui_state->mem_row, _ui_getMemFormName,
                              _ui_getMemFormValue);
        return;
    }

    if (ui_state->mem_actions) {
        // What to do with the slot: its name on top
        channel_t ch;
        if (memch_read(ui_state->mem_slot, &ch))
            _ui_title(color_white, "#%u %.10s", ui_state->mem_slot + 1,
                      ch.name);
        else
            _ui_title(color_white, "#%u (empty)", ui_state->mem_slot + 1);
        _ui_drawMenuList(ui_state->mem_action, _ui_getMemoryActionName);
        return;
    }

    // The slots; the last action's result in the title for a moment
    if (ui_state->mem_status != NULL)
        _ui_title(yellow_fab413, "%s", ui_state->mem_status);
    else
        _ui_title(color_white, CHEDIT_NAME);
    _ui_drawMenuListValue(ui_state, ui_state->mem_slot, _ui_getMemorySlotName,
                          _ui_getMemorySlotFreq);
}
#endif

#ifdef CONFIG_CHLIST_EDIT
/*
 * Menu > Channel list: the channel list edited on the radio
 * (core/chlist_edit.h), drawn from the editor's model and ui_state->chl.
 */
static const ui_state_t *chlUi;

/** A mode's name as the list editor shows it */
static const char *_ui_chlModeName(uint8_t mode)
{
    switch (mode) {
        case OPMODE_FM:
            return "FM";
        case OPMODE_DMR:
            return "DMR";
        case OPMODE_M17:
            return "M17";
        case OPMODE_TETRA:
            return "TETRA";
        case OPMODE_NXDN:
            return "NXDN";
        case OPMODE_P25:
            return "P25";
        case OPMODE_DSTAR:
            return "D-STAR";
        case OPMODE_YSF:
            return "YSF";
        case OPMODE_DPMR:
            return "dPMR";
        default:
            return "?";
    }
}

/** A key algorithm's name (enum keyringAlg) */
static const char *_ui_chlAlgName(uint8_t alg)
{
    switch (alg) {
        case 1:
            return "Scrambler";
        case 2:
            return "Basic";
        case 3:
            return "Enhanced";
        case 4:
            return "TEA1";
        case 5:
            return "TEA2";
        case 6:
            return "TEA3";
        case 7:
            return "AES-256";
        case 8:
            return "Hytera";
        default:
            return "None";
    }
}

/** A frequency with five decimals: 446.00625 */
static void _ui_chlFreq(char *buf, size_t max_len, uint32_t hz)
{
    sniprintf(buf, max_len, "%lu.%05lu", (unsigned long)(hz / 1000000),
              (unsigned long)(hz % 1000000 / 10));
}

/** The key of a channel as a line: a number, or the end of its hex digits */
static void _ui_chlKeyText(char *buf, size_t max_len, const struct cheKey *k)
{
    if (k->alg == 2)
        sniprintf(buf, max_len, "%u", k->key[0]);
    else if (k->alg == 1)
        sniprintf(buf, max_len, "%u", k->key[0] | (k->key[1] << 8));
    else if (k->keyLen <= 5)
        sniprintf(buf, max_len, "%02x%02x%02x%02x%02x", k->key[0], k->key[1],
                  k->key[2], k->key[3], k->key[4]);
    else
        sniprintf(buf, max_len, "..%02x%02x%02x", k->key[k->keyLen - 3],
                  k->key[k->keyLen - 2], k->key[k->keyLen - 1]);
}

/** The protocol a mode's keys belong to (enum keyringProto), -1 for none */
int _ui_chlKeyProto(uint8_t mode)
{
    switch (mode) {
        case OPMODE_DMR:
            return 0;
        case OPMODE_NXDN:
            return 1;
        case OPMODE_P25:
            return 2;
        case OPMODE_TETRA:
            return 3;
        case OPMODE_DPMR:
            return 4;
        default:
            return -1;
    }
}

/** A mode with a transmit side: a TX frequency and RX only */
static bool _ui_chlTransmits(uint8_t mode)
{
    return (mode == OPMODE_FM) || (mode == OPMODE_DMR)
        || (mode == OPMODE_NXDN) || (mode == OPMODE_P25)
        || (mode == OPMODE_DSTAR) || (mode == OPMODE_YSF)
        || (mode == OPMODE_M17)
#ifdef CONFIG_DPMR_TX
        || (mode == OPMODE_DPMR)
#endif
        ;
}

uint8_t _ui_chlFormRows(size_t channel, uint8_t *out)
{
    const struct cheChannel *c = che_get(channel);
    uint8_t n = 0;

    if (c == NULL)
        return 0;
    out[n++] = CF_NAME;
    out[n++] = CF_MODE;
    out[n++] = CF_RX;
    bool tx = _ui_chlTransmits(c->mode);
    if (tx)
        out[n++] = CF_TX;
    switch (c->mode) {
        case OPMODE_FM:
            out[n++] = CF_WIDTH;
            out[n++] = CF_RX_TONE;
            out[n++] = CF_TX_TONE;
            break;
        case OPMODE_DMR:
            out[n++] = CF_CC;
            out[n++] = CF_RS;
            if (tx)
                out[n++] = CF_TS;
            break;
        case OPMODE_NXDN:
            out[n++] = CF_RATE;
            out[n++] = CF_ROLE;
            break;
        case OPMODE_P25:
            out[n++] = CF_NAC;
            out[n++] = CF_TG;
            out[n++] = CF_ID;
            break;
        case OPMODE_DPMR:
            out[n++] = CF_CC;
            if (tx)
                out[n++] = CF_TG;
            break;
        default:
            break;
    }
    int proto = _ui_chlKeyProto(c->mode);
    if (proto >= 0) {
        struct cheKey k;
        out[n++] = CF_KEYTYPE;
        if (che_key(channel, (uint8_t)proto, &k)) {
            /* Basic Privacy (both), TEA and dPMR send no key ID */
            if (k.alg != 2 && k.alg != 8 && (k.alg < 4 || k.alg > 6)
                && c->mode != OPMODE_DPMR)
                out[n++] = CF_KEYID;
            out[n++] = CF_KEY;
        }
    }
    if (tx)
        out[n++] = CF_RX_ONLY;
    if (che_zoneCount() > 0)
        out[n++] = CF_ZONES;
    return n;
}

/** A mode this firmware can receive */
static bool _ui_chlModeBuilt(uint8_t mode)
{
    switch (mode) {
        case OPMODE_FM:
            return true;
#ifdef CONFIG_DMR_RX
        case OPMODE_DMR:
            return true;
#endif
#ifdef CONFIG_TETRA
        case OPMODE_TETRA:
            return true;
#endif
#ifdef CONFIG_NXDN_RX
        case OPMODE_NXDN:
            return true;
#endif
#ifdef CONFIG_P25_RX
        case OPMODE_P25:
            return true;
#endif
#ifdef CONFIG_DSTAR
        case OPMODE_DSTAR:
            return true;
#endif
#ifdef CONFIG_YSF
        case OPMODE_YSF:
            return true;
#endif
#ifdef CONFIG_DPMR
        case OPMODE_DPMR:
            return true;
#endif
#ifdef CONFIG_M17
        case OPMODE_M17:
            return true;
#endif
        default:
            return false;
    }
}

size_t _ui_chlModeCount(uint8_t mode)
{
    size_t n = 0;

    for (size_t i = 0; i < che_count(); i++)
        if (che_get(i)->mode == mode)
            n++;
    return n;
}

uint8_t _ui_chlModeList(uint8_t *out)
{
    static const uint8_t all[CHL_MODES_MAX] = {
        OPMODE_FM, OPMODE_DMR, OPMODE_TETRA, OPMODE_NXDN, OPMODE_P25,
        OPMODE_DSTAR, OPMODE_YSF, OPMODE_DPMR, OPMODE_M17
    };
    uint8_t n = 0;

    for (uint8_t i = 0; i < CHL_MODES_MAX; i++)
        if (_ui_chlModeBuilt(all[i]) || _ui_chlModeCount(all[i]) > 0)
            out[n++] = all[i];
    return n;
}

static bool _ui_chlInView(uint8_t page, uint16_t arg, size_t ch)
{
    const struct cheChannel *c = che_get(ch);

    if (c == NULL)
        return false;
    switch (page) {
        case CHL_LIST:
            return c->mode == arg;
        case CHL_ZCHAN:
            return che_inZone(ch, arg);
        case CHL_ZADD:
            return !che_inZone(ch, arg);
        default:
            return false;
    }
}

size_t _ui_chlViewCount(uint8_t page, uint16_t arg)
{
    size_t n = 0;

    for (size_t i = 0; i < che_count(); i++)
        if (_ui_chlInView(page, arg, i))
            n++;
    return n;
}

int _ui_chlViewAt(uint8_t page, uint16_t arg, size_t pos)
{
    for (size_t i = 0; i < che_count(); i++) {
        if (_ui_chlInView(page, arg, i)) {
            if (pos == 0)
                return (int)i;
            pos--;
        }
    }
    return -1;
}

int _ui_chlViewPos(uint8_t page, uint16_t arg, size_t channel)
{
    int pos = 0;

    if (!_ui_chlInView(page, arg, channel))
        return -1;
    for (size_t i = 0; i < channel; i++)
        if (_ui_chlInView(page, arg, i))
            pos++;
    return pos;
}

/** The rows of a list, any number of them (the generic ones take 255) */
static void _ui_chlRows(uint16_t sel, uint16_t count, bool edit,
                        void (*name)(char *, size_t, uint16_t),
                        void (*value)(char *, size_t, uint16_t))
{
    point_t pos;
    uint16_t row_h;
    uint8_t rows;

    _ui_listRows(&pos, &row_h, &rows);
    uint16_t first = _ui_listFirst(sel, rows, count);
    for (uint16_t item = 0; item < rows && first + item < count; item++) {
        char n[40] = "";
        char v[28] = "";
        uint16_t i = (uint16_t)(first + item);
        color_t col = color_white;

        name(n, sizeof(n), i);
        if (value != NULL)
            value(v, sizeof(v), i);
        if (i == sel) {
            bool full = !edit;
#ifdef CONFIG_UI_STATUS_BAR
            color_t rect = listSelected;
#else
            color_t rect = color_white;
#endif
            col = edit ? color_white : color_black;
            point_t rp = { 0, (uint16_t)(pos.y - row_h + 3) };
            _ui_selectBar(rp, row_h, rect, full);
        }
        _ui_printNameValue(pos, col, n, v);
        pos.y += row_h;
    }
#ifdef CONFIG_UI_STATUS_BAR
    if (edit)
        _ui_drawFooter("Set", "Cancel");
    else
        _ui_drawFooter("Select", "Back");
#endif
}

static void _ui_chlTitle(const char *text)
{
    _ui_title(color_white, "%s", text);
}

/** The last action's result in the title, else the text */
static void _ui_chlStatusTitle(const ui_state_t *u, const char *text)
{
    if (u->chl.status != NULL)
        _ui_title(yellow_fab413, "%s", u->chl.status);
    else
        _ui_chlTitle(text);
}

/** What the channel pages show: their page and its mode or zone */
static uint8_t _ui_chlViewPage(void)
{
    return chlUi->chl.page;
}

static uint16_t _ui_chlViewArg(void)
{
    return (chlUi->chl.page == CHL_LIST) ? chlUi->chl.mode
                                         : chlUi->chl.zone;
}

/** A channel of the view: "12 Home", mode letter and frequency */
static void _ui_chlListName(char *buf, size_t max_len, uint16_t pos)
{
    int ch = _ui_chlViewAt(_ui_chlViewPage(), _ui_chlViewArg(), pos);
    const struct cheChannel *c = che_get((size_t)ch);

    if (c == NULL) {
        buf[0] = '\0';
        return;
    }
    sniprintf(buf, max_len, "%u %s", ch + 1, c->name[0] ? c->name : "-");
}

static void _ui_chlListValue(char *buf, size_t max_len, uint16_t pos)
{
    int ch = _ui_chlViewAt(_ui_chlViewPage(), _ui_chlViewArg(), pos);
    const struct cheChannel *c = che_get((size_t)ch);
    char tag[3] = { 0 };

    buf[0] = '\0';
    if (c != NULL) {
        tag[0] = _ui_chlModeName(c->mode)[0];
        tag[1] = ' ';
    }
    if (c != NULL)
        sniprintf(buf, max_len, "%s%lu.%03lu",
                  (c->mode == OPMODE_FM || chlUi->chl.page == CHL_LIST)
                      ? "" : tag,
                  (unsigned long)(c->rxHz / 1000000),
                  (unsigned long)(c->rxHz % 1000000 / 1000));
}

static void _ui_chlActionName(char *buf, size_t max_len, uint16_t i)
{
    static const char *const names[CHA_NUM] = {
        "Edit channel", "Add channel", "Delete channel", "Move up",
        "Move down"
    };

    if (chlUi->chl.armed && chlUi->chl.action == i && i == CHA_DELETE)
        sniprintf(buf, max_len, "Green again: delete");
    else
        sniprintf(buf, max_len, "%s", names[i]);
}

/** The list's own actions, last rows of the modes and of the zones */
static void _ui_chlTopName(char *buf, size_t max_len, uint16_t t)
{
    static const char *const names[CHT_NUM] = {
        "Save list", "Discard edits", "Restore flashed list"
    };

    if (chlUi->chl.armed && t == CHT_RESTORE)
        sniprintf(buf, max_len, "Green again: restore");
    else
        sniprintf(buf, max_len, "%s", names[t]);
}

/** The modes, "DMR (3)", then the list's actions */
static void _ui_chlModeRowName(char *buf, size_t max_len, uint16_t i)
{
    uint8_t modes[CHL_MODES_MAX];
    uint8_t n = _ui_chlModeList(modes);

    if (i < n)
        sniprintf(buf, max_len, "%s (%u)", _ui_chlModeName(modes[i]),
                  (unsigned)_ui_chlModeCount(modes[i]));
    else
        _ui_chlTopName(buf, max_len, (uint16_t)(i - n));
}

/** The zones, "Home" and its channel count, New zone, the list's actions */
static void _ui_chlZoneName(char *buf, size_t max_len, uint16_t z)
{
    size_t zc = che_zoneCount();

    if (z < zc)
        sniprintf(buf, max_len, "%s", che_zoneName(z));
    else if (z == zc)
        sniprintf(buf, max_len, "New zone");
    else
        _ui_chlTopName(buf, max_len, (uint16_t)(z - zc - 1));
}

static void _ui_chlZoneValue(char *buf, size_t max_len, uint16_t z)
{
    buf[0] = '\0';
    if (z < che_zoneCount())
        sniprintf(buf, max_len, "%u", (unsigned)che_zoneSize(z));
}

static void _ui_chlZoneActionName(char *buf, size_t max_len, uint16_t i)
{
    static const char *const names[CHZ_NUM] = {
        "Rename", "Channels", "Add channels", "Delete"
    };

    if (i == CHZ_DELETE && chlUi->chl.armed)
        sniprintf(buf, max_len, "Green again: delete");
    else
        sniprintf(buf, max_len, "%s", names[i]);
}

/** The zones of the channel being edited, with a tick box each */
static void _ui_chlTickName(char *buf, size_t max_len, uint16_t z)
{
    sniprintf(buf, max_len, "%s", che_zoneName(z));
}

static void _ui_chlTickValue(char *buf, size_t max_len, uint16_t z)
{
    sniprintf(buf, max_len, "%s",
              che_inZone(chlUi->chl.sel, z) ? "[x]" : "[ ]");
}

/** The zones of a channel in one line: "Home, GO", "2 zones", None */
static void _ui_chlZonesText(char *buf, size_t max_len, size_t ch)
{
    size_t n = che_zonesOf(ch);

    if (n == 0) {
        sniprintf(buf, max_len, "None");
    } else if (n > 2) {
        sniprintf(buf, max_len, "%u zones", (unsigned)n);
    } else {
        char tmp[2 * CHE_ZONE_NAME_MAX + 4] = "";
        for (size_t z = 0; z < che_zoneCount(); z++) {
            if (!che_inZone(ch, z))
                continue;
            if (tmp[0] != '\0')
                strncat(tmp, ", ", sizeof(tmp) - strlen(tmp) - 1);
            strncat(tmp, che_zoneName(z), sizeof(tmp) - strlen(tmp) - 1);
        }
        /* Two long names do not fit the row: count them */
        if (strlen(tmp) > 14)
            sniprintf(buf, max_len, "%u zones", (unsigned)n);
        else
            sniprintf(buf, max_len, "%s", tmp);
    }
}

static void _ui_chlExitName(char *buf, size_t max_len, uint16_t i)
{
    static const char *const names[3] = { "Save and restart", "Discard",
                                          "Keep editing" };

    sniprintf(buf, max_len, "%s", names[i]);
}

/** A contact's ID: "3020" for a DMR one, "N 100" NXDN, "P 500" P25 */
static void _ui_chlContactId(char *buf, size_t max_len, uint32_t key)
{
    if ((key & CHE_KEY_TETRA) == CHE_KEY_TETRA && !(key & 0xfc000000))
        sniprintf(buf, max_len, "%lu", (unsigned long)(key & 0xffffff));
    else if (key & CHLIST_NXDN_NAME)
        sniprintf(buf, max_len, "N %lu", (unsigned long)(key & 0xffff));
    else if (key & CHLIST_P25_NAME)
        sniprintf(buf, max_len, "P %lu", (unsigned long)(key & 0xffff));
    else
        sniprintf(buf, max_len, "%lu", (unsigned long)key);
}

/** The kinds of contacts to show: those in the list, and those that can be
 * added for the modes built in. @return how many */
uint8_t _ui_chlKindList(uint8_t *out)
{
    uint8_t n = 0;

    for (uint8_t k = 0; k < CHE_CT_NUM; k++) {
        bool show = che_contactKindCount(k) > 0;
#ifdef CONFIG_DMR_RX
        show = show || (k == CHE_CT_DMR);
#endif
#ifdef CONFIG_TETRA
        show = show || (k == CHE_CT_GSSI) || (k == CHE_CT_ISSI);
#endif
        if (show)
            out[n++] = k;
    }
    return n;
}

static const char *_ui_chlKindName(uint8_t kind)
{
    static const char *const names[CHE_CT_NUM] = {
        "DMR", "TETRA GSSI", "TETRA ISSI", "NXDN", "P25"
    };

    return (kind < CHE_CT_NUM) ? names[kind] : "";
}

/** @return true if contacts of a kind can be added on the radio */
bool _ui_chlKindAdds(uint8_t kind)
{
    return (kind == CHE_CT_DMR) || (kind == CHE_CT_GSSI)
        || (kind == CHE_CT_ISSI);
}

/** The fields of a contact's form (enum chlistContactRows). @return how
 * many, 0 without a contact */
uint8_t _ui_chlContactFields(size_t contact, uint8_t *out)
{
    int kind = che_contactKind(contact);
    uint8_t n = 0;

    if (kind < 0)
        return 0;
    out[n++] = CC_NAME;
    out[n++] = CC_ID;
    if (kind == CHE_CT_GSSI || kind == CHE_CT_ISSI)
        out[n++] = CC_TYPE;
    if (_ui_chlKindAdds((uint8_t)kind))
        out[n++] = CC_DELETE;
    return n;
}

/** The kinds, then the list's actions */
static void _ui_chlKindRowName(char *buf, size_t max_len, uint16_t i)
{
    uint8_t kinds[CHE_CT_NUM];
    uint8_t n = _ui_chlKindList(kinds);

    if (i < n)
        sniprintf(buf, max_len, "%s", _ui_chlKindName(kinds[i]));
    else
        _ui_chlTopName(buf, max_len, (uint16_t)(i - n));
}

static void _ui_chlKindRowValue(char *buf, size_t max_len, uint16_t i)
{
    uint8_t kinds[CHE_CT_NUM];

    buf[0] = '\0';
    if (i < _ui_chlKindList(kinds))
        sniprintf(buf, max_len, "%u",
                  (unsigned)che_contactKindCount(kinds[i]));
}

/** The contacts of a kind, name and ID, then New contact */
static void _ui_chlContactName(char *buf, size_t max_len, uint16_t i)
{
    int c = che_contactKindAt(chlUi->chl.ckind, i);
    const char *name;

    if (c >= 0 && che_contact((size_t)c, NULL, &name))
        sniprintf(buf, max_len, "%s", name[0] ? name : "-");
    else
        sniprintf(buf, max_len, "New contact");
}

static void _ui_chlContactValue(char *buf, size_t max_len, uint16_t i)
{
    uint32_t key;

    int c = che_contactKindAt(chlUi->chl.ckind, i);

    buf[0] = '\0';
    if (c >= 0 && che_contact((size_t)c, &key, NULL))
        _ui_chlContactId(buf, max_len, key);
}

static void _ui_chlContactRowName(char *buf, size_t max_len, uint16_t i)
{
    static const char *const names[CC_NUM] = { "Name", "ID", "Type",
                                               "Delete" };
    uint8_t fields[CC_NUM];

    buf[0] = '\0';
    if (i >= _ui_chlContactFields(chlUi->chl.contact, fields))
        return;
    if (fields[i] == CC_DELETE && chlUi->chl.armed)
        sniprintf(buf, max_len, "Green again: delete");
    else
        sniprintf(buf, max_len, "%s", names[fields[i]]);
}

static void _ui_chlContactRowValue(char *buf, size_t max_len, uint16_t i)
{
    uint32_t key;
    const char *name;
    uint8_t fields[CC_NUM];

    buf[0] = '\0';
    if (i >= _ui_chlContactFields(chlUi->chl.contact, fields)
        || !che_contact(chlUi->chl.contact, &key, &name))
        return;
    i = fields[i];
    if (i == CC_NAME) {
        /* The label stays: a long name is cut to leave room for it */
        if (strlen(name) > 17)
            sniprintf(buf, max_len, "%.16s.", name);
        else
            sniprintf(buf, max_len, "%s", name[0] ? name : "-");
    } else if (i == CC_ID) {
        if (chlUi->chl.typing != 0)
            sniprintf(buf, max_len, "%s_", chlUi->chl.digits);
        else
            _ui_chlContactId(buf, max_len, key);
    } else if (i == CC_TYPE) {
        sniprintf(buf, max_len, "%s",
                  (che_contactKind(chlUi->chl.contact) == CHE_CT_ISSI)
                      ? "Radio (ISSI)" : "Group (GSSI)");
    }
}

static const uint8_t *chlRows;
static uint8_t chlRowCount;

static void _ui_chlFormName(char *buf, size_t max_len, uint16_t i)
{
    const struct cheChannel *c = che_get(chlUi->chl.sel);
    const char *s = "";

    if (c == NULL || i >= chlRowCount)
        return;
    switch (chlRows[i]) {
        case CF_NAME:
            s = "Name";
            break;
        case CF_MODE:
            s = "Mode";
            break;
        case CF_RX:
            s = "RX";
            break;
        case CF_TX:
            s = "TX";
            break;
        case CF_WIDTH:
            s = "Width";
            break;
        case CF_RX_TONE:
            s = "RX tone";
            break;
        case CF_TX_TONE:
            s = "TX tone";
            break;
        case CF_CC:
            s = (c->mode == OPMODE_DPMR) ? "Channel code" : "Colour code";
            break;
        case CF_TS:
            s = "TX timeslot";
            break;
        case CF_RS:
            s = "RX timeslot";
            break;
        case CF_NAC:
            s = "NAC";
            break;
        case CF_TG:
            s = (c->mode == OPMODE_DPMR) ? "Called ID" : "TX talkgroup";
            break;
        case CF_ID:
            s = "TX radio ID";
            break;
        case CF_RATE:
            s = "Rate";
            break;
        case CF_ROLE:
            s = "Role";
            break;
        case CF_KEYTYPE:
            s = (c->mode == OPMODE_TETRA) ? "Cipher" : "Key type";
            break;
        case CF_KEYID:
            s = "Key ID";
            break;
        case CF_KEY:
            s = "Key";
            break;
        case CF_RX_ONLY:
            /* An M17 channel transmits unless this is on */
            s = (c->mode == OPMODE_M17) ? "TX inhibit" : "RX only";
            break;
        case CF_ZONES:
            s = "Zones";
            break;
    }
    sniprintf(buf, max_len, "%s", s);
}

static void _ui_chlFormValue(char *buf, size_t max_len, uint16_t i)
{
    size_t ch = chlUi->chl.sel;
    const struct cheChannel *c = che_get(ch);
    buf[0] = '\0';

    if (c == NULL || i >= chlRowCount)
        return;
    uint8_t row = chlRows[i];

    if (chlUi->chl.typing == row && row != 0) {
        const char *d = chlUi->chl.digits;
        size_t len = strlen(d);
        if ((row == CF_RX || row == CF_TX) && len > 3)
            sniprintf(buf, max_len, "%.3s.%s_", d, d + 3);
        else
            sniprintf(buf, max_len, "%s_", d);
        return;
    }

    struct cheKey k;
    int proto = _ui_chlKeyProto(c->mode);
    bool haveKey = (proto >= 0) && che_key(ch, (uint8_t)proto, &k);

    switch (row) {
        case CF_NAME:
            sniprintf(buf, max_len, "%s", c->name[0] ? c->name : "-");
            break;
        case CF_MODE:
            sniprintf(buf, max_len, "%s", _ui_chlModeName(c->mode));
            break;
        case CF_RX:
            _ui_chlFreq(buf, max_len, c->rxHz);
            break;
        case CF_TX:
            _ui_chlFreq(buf, max_len, c->txHz);
            break;
        case CF_WIDTH:
            sniprintf(buf, max_len, "%s",
                      (c->bandwidth & 2) ? "AM"
                      : (c->bandwidth & 1) ? "25 kHz" : "12.5 kHz");
            break;
        case CF_RX_TONE:
            if (!(c->rxTone & 0x80))
                sniprintf(buf, max_len, "%s", currentLanguage->off);
            else
                _ui_toneName(buf, max_len, c->rxTone & 0x7f,
                             c->toneFlags & CHLIST_RX_DCS,
                             c->toneFlags & CHLIST_RX_DCS_INV);
            break;
        case CF_TX_TONE:
            if (!(c->txTone & 0x80))
                sniprintf(buf, max_len, "%s", currentLanguage->off);
            else
                _ui_toneName(buf, max_len, c->txTone & 0x7f,
                             c->toneFlags & CHLIST_TX_DCS,
                             c->toneFlags & CHLIST_TX_DCS_INV);
            break;
        case CF_CC:
            if (c->mode == OPMODE_DPMR && c->rxTone != 0)
                sniprintf(buf, max_len, "%u", (c->rxTone & 0x7f) - 1);
            else if (CHLIST_DMR_CC(c->rxTone) == 0)
                sniprintf(buf, max_len, "Settings");
            else
                sniprintf(buf, max_len, "%u", CHLIST_DMR_CC(c->rxTone) - 1);
            break;
        case CF_RS:
            /* RS(n) in the list, in rxTone's bits 5-6 */
            switch (CHLIST_DMR_RS(c->rxTone)) {
                case 1:
                    sniprintf(buf, max_len, "TS1");
                    break;
                case 2:
                    sniprintf(buf, max_len, "TS2");
                    break;
                case 3:
                    sniprintf(buf, max_len, "Both");
                    break;
                default:
                    sniprintf(buf, max_len, "Settings");
                    break;
            }
            break;
        case CF_TS:
            /* TS(n) in the list, in txTone: 0 Settings > DMR's */
            if (c->txTone == 1 || c->txTone == 2)
                sniprintf(buf, max_len, "TS%u", c->txTone);
            else
                sniprintf(buf, max_len, "Settings");
            break;
        case CF_NAC:
            if (che_nac(c) < 0)
                sniprintf(buf, max_len, "Any");
            else
                sniprintf(buf, max_len, "%03X", che_nac(c));
            break;
        case CF_TG: {
#ifdef CONFIG_DPMR_TX
            if (c->mode == OPMODE_DPMR) {
                uint32_t to = chlist_dpmrCalled(c->toneFlags, c->spare);
                char id[DPMR_ID_TEXT] = "";
                dpmr_idText(to, id);
                sniprintf(buf, max_len, "%s", (to == 0) ? "Settings" : id);
                break;
            }
#endif
            unsigned tg = c->rxTone | (c->txTone << 8);
            if (tg == 0)
                sniprintf(buf, max_len, "Settings");
            else
                sniprintf(buf, max_len, "%u", tg);
            break;
        }
        case CF_ID: {
            unsigned long id = c->toneFlags | ((unsigned long)c->spare << 8);
            if (id == 0)
                sniprintf(buf, max_len, "Settings");
            else
                sniprintf(buf, max_len, "%lu", id);
            break;
        }
        case CF_RATE:
            sniprintf(buf, max_len, "%s",
                      (c->flags & CHLIST_NXDN96) ? "NXDN96" : "NXDN48");
            break;
        case CF_ROLE:
            sniprintf(buf, max_len, "%s",
                      (c->flags & CHLIST_CONTROL) ? "Control"
                      : (c->flags & CHLIST_TRAFFIC) ? "Traffic" : "Normal");
            break;
        case CF_KEYTYPE:
            sniprintf(buf, max_len, "%s",
                      haveKey ? _ui_chlAlgName(k.alg) : "None");
            break;
        case CF_KEYID:
            sniprintf(buf, max_len, "%u", haveKey ? k.keyId : 0);
            break;
        case CF_KEY:
            if (haveKey)
                _ui_chlKeyText(buf, max_len, &k);
            break;
        case CF_RX_ONLY:
            sniprintf(buf, max_len, "%s", chlist_rxOnly(c->mode, c->flags)
                                              ? "Yes" : "No");
            break;
        case CF_ZONES:
            _ui_chlZonesText(buf, max_len, ch);
            break;
    }
}

/** The typed text, in lines of 16 under a title (names are shorter) */
static void _ui_chlDrawText(const ui_state_t *u)
{
    static const color_t hintGrey = { 150, 150, 150, 255 };
    static const char *const titles[] = { "Name", "Key (hex)", "New zone",
                                          "Zone name", "Contact name" };
    const char *buf = u->chl.buf;
    bool key = (u->chl.text == CT_KEY);
    _ui_title(color_white, "%s", titles[u->chl.text]);
    uint16_t rect_width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
    uint16_t rect_height = (CONFIG_SCREEN_HEIGHT
                            - (layout.top_h + layout.bottom_h)) / 2;
    point_t rect_origin = { (CONFIG_SCREEN_WIDTH - rect_width) / 2,
                            (CONFIG_SCREEN_HEIGHT - rect_height) / 2 };
    if (key) {
        /* Room for four lines of digits */
        rect_origin.y = (uint16_t)(layout.top_h + 2);
        rect_height = 60;
    }
    _ui_typeBox(rect_origin, rect_width, rect_height);
    if (!key) {
        gfx_printLine(1, 1, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.menu_font,
                      TEXT_ALIGN_CENTER, color_white, buf);
        _ui_drawTypingCursor(u, layout.menu_font, buf);
    } else {
        /* A key of up to 64 digits: four lines of 16 */
        size_t len = strlen(buf);
        point_t p = { (uint16_t)(layout.horizontal_pad + 4),
                      (uint16_t)(rect_origin.y + 14) };
        for (size_t at = 0; at < len || at == 0; at += 16) {
            char line[17];
            snprintf(line, sizeof(line), "%.16s", buf + at);
            gfx_print(p, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, color_white, "%s",
                      line);
            p.y += 14;
        }
    }
    point_t hint = { layout.horizontal_pad,
                     (uint16_t)(rect_origin.y + rect_height + 16) };
    gfx_print(hint, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, hintGrey,
              key ? "2, 3: a-f by pressing again" : "Arrows: delete");
    hint.y += 14;
    gfx_print(hint, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, hintGrey,
              "OK: keep  Back: cancel");
}

void _ui_drawChlist(ui_state_t *ui_state)
{
    gfx_clearScreen();
    chlUi = ui_state;

    switch (ui_state->chl.page) {
        case CHL_TEXT:
            _ui_chlDrawText(ui_state);
            break;
        case CHL_FORM: {
            uint8_t rows[CF_NUM];
            chlRowCount = _ui_chlFormRows(ui_state->chl.sel, rows);
            chlRows = rows;
            char title[24];
            sniprintf(title, sizeof(title), "Channel %u",
                      ui_state->chl.sel + 1);
            if (ui_state->chl.status == NULL && ui_state->chl.typing != 0)
                _ui_title(yellow_fab413, "Type, green keeps");
            else
                _ui_chlStatusTitle(ui_state, title);
            uint16_t sel = ui_state->chl.row;
            if (sel >= chlRowCount && chlRowCount > 0)
                sel = (uint16_t)(chlRowCount - 1);
            _ui_chlRows(sel, chlRowCount, ui_state->chl.edit, _ui_chlFormName,
                        _ui_chlFormValue);
            break;
        }
        case CHL_ACTIONS: {
            const struct cheChannel *c = che_get(ui_state->chl.sel);
            char title[24] = "Channel";
            if (c != NULL)
                sniprintf(title, sizeof(title), "%u %.12s",
                          ui_state->chl.sel + 1, c->name);
            _ui_chlTitle(title);
            _ui_chlRows(ui_state->chl.action, CHA_NUM, false,
                        _ui_chlActionName, NULL);
            break;
        }
        case CHL_MODES: {
            uint8_t modes[CHL_MODES_MAX];
            uint8_t n = _ui_chlModeList(modes);
            _ui_chlStatusTitle(ui_state, che_dirty() ? "Edit channels *"
                                                     : "Edit channels");
            _ui_chlRows(ui_state->chl.top, (uint16_t)(n + CHT_NUM), false,
                        _ui_chlModeRowName, NULL);
            break;
        }
        case CHL_ZTICK: {
            const struct cheChannel *c = che_get(ui_state->chl.sel);
            char title[24] = "Zones";
            if (c != NULL)
                sniprintf(title, sizeof(title), "Zones: %.8s", c->name);
            _ui_chlStatusTitle(ui_state, title);
            if (che_zoneCount() == 0)
                gfx_print(layout.line2_pos, layout.menu_font,
                          TEXT_ALIGN_CENTER, color_white, "No zones");
            _ui_chlRows(ui_state->chl.tick, (uint16_t)che_zoneCount(), false,
                        _ui_chlTickName, _ui_chlTickValue);
            break;
        }
        case CHL_ZONES:
            _ui_chlStatusTitle(ui_state, che_dirty() ? "Edit zones *"
                                                     : "Edit zones");
            _ui_chlRows(ui_state->chl.zone,
                        (uint16_t)(che_zoneCount() + 1 + CHT_NUM), false,
                        _ui_chlZoneName, _ui_chlZoneValue);
            break;
        case CHL_KINDS: {
            uint8_t kinds[CHE_CT_NUM];
            uint8_t n = _ui_chlKindList(kinds);
            _ui_chlStatusTitle(ui_state, che_dirty() ? "Edit contacts *"
                                                     : "Edit contacts");
            _ui_chlRows(ui_state->chl.ctop, (uint16_t)(n + CHT_NUM), false,
                        _ui_chlKindRowName, _ui_chlKindRowValue);
            break;
        }
        case CHL_CONTACTS: {
            uint8_t kind = ui_state->chl.ckind;
            size_t n = che_contactKindCount(kind);
            _ui_chlStatusTitle(ui_state, _ui_chlKindName(kind));
            _ui_chlRows(ui_state->chl.cpos,
                        (uint16_t)(n + (_ui_chlKindAdds(kind) ? 1 : 0)),
                        false, _ui_chlContactName, _ui_chlContactValue);
            break;
        }
        case CHL_CONTACT: {
            uint8_t fields[CC_NUM];
            uint16_t rows = _ui_chlContactFields(ui_state->chl.contact,
                                                 fields);
            uint16_t sel = ui_state->chl.row;

            if (rows > 0 && sel >= rows)
                sel = (uint16_t)(rows - 1);
            if (ui_state->chl.status == NULL && ui_state->chl.typing != 0)
                _ui_title(yellow_fab413, "Type, green keeps");
            else
                _ui_chlStatusTitle(ui_state, "Contact");
            _ui_chlRows(sel, rows, false, _ui_chlContactRowName,
                        _ui_chlContactRowValue);
            break;
        }
        case CHL_ZONE_ACTIONS:
            _ui_chlTitle(che_zoneName(ui_state->chl.zone));
            _ui_chlRows(ui_state->chl.zaction, CHZ_NUM, false,
                        _ui_chlZoneActionName, NULL);
            break;
        case CHL_ZCHAN:
        case CHL_ZADD: {
            char title[24];
            size_t n = _ui_chlViewCount(ui_state->chl.page,
                                        ui_state->chl.zone);
            sniprintf(title, sizeof(title),
                      (ui_state->chl.page == CHL_ZCHAN) ? "In %.12s"
                                                        : "To %.12s",
                      che_zoneName(ui_state->chl.zone));
            _ui_chlStatusTitle(ui_state, title);
            if (n == 0)
                gfx_print(layout.line2_pos, layout.menu_font,
                          TEXT_ALIGN_CENTER, color_white, "No channels");
            _ui_chlRows(ui_state->chl.pos, (uint16_t)n, false,
                        _ui_chlListName, _ui_chlListValue);
            break;
        }
        case CHL_EXIT:
            _ui_chlTitle("Save changes?");
            _ui_chlRows(ui_state->chl.exitSel, 3, false, _ui_chlExitName,
                        NULL);
            break;
        case CHL_SAVING:
            _ui_title(color_white, "Channel list");
            gfx_print(layout.line2_pos, layout.top_font, TEXT_ALIGN_CENTER,
                      yellow_fab413,
                      ui_state->chl.restored ? "Restoring..." : "Saving...");
            /* On the screen: the write that blocks the UI can start */
            ui_state->chl.drawn = true;
            gfx_print(layout.line3_pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER,
                      color_white, "Do not turn the radio off");
            break;
        case CHL_DONE:
            _ui_title(color_white, "Channel list");
            if (ui_state->chl.result == 0)
                gfx_print(layout.line2_pos, layout.top_font,
                          TEXT_ALIGN_CENTER, yellow_fab413,
                          ui_state->chl.restored ? "Restored" : "Saved");
            else
                gfx_print(layout.line2_pos, layout.top_font,
                          TEXT_ALIGN_CENTER, yellow_fab413, "Failed (%d)",
                          ui_state->chl.result);
            gfx_print(layout.line3_pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER,
                      color_white,
                      ui_state->chl.result == 0 ? "Restarting..." : "Back");
            break;
        default: {
            /* CHL_LIST: the channels of a mode */
            size_t n = _ui_chlViewCount(CHL_LIST, ui_state->chl.mode);
            char title[16];
            sniprintf(title, sizeof(title), "%s%s",
                      _ui_chlModeName(ui_state->chl.mode),
                      che_dirty() ? " *" : "");
            _ui_chlStatusTitle(ui_state, title);
            if (n == 0)
                gfx_print(layout.line2_pos, layout.menu_font,
                          TEXT_ALIGN_CENTER, color_white, "No channels");
            _ui_chlRows(ui_state->chl.pos, (uint16_t)n, false,
                        _ui_chlListName, _ui_chlListValue);
            break;
        }
    }
}
#endif /* CONFIG_CHLIST_EDIT */

int _ui_getAccessibilityEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_accessibility_num) return -1;
    sniprintf(buf, max_len, "%s", settings_accessibility_items[index]);
    return 0;
}

int _ui_getAccessibilityValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_accessibility_num) return -1;
    uint8_t value = 0;
    switch(index)
    {
        case A_LEVEL:
        {
            value = last_state.settings.vpLevel;
            switch (value)
            {
                case vpNone:
                    sniprintf(buf, max_len, "%s", currentLanguage->off);
                    break;
                case vpBeep:
                    sniprintf(buf, max_len, "%s", currentLanguage->beep);
                    break;
                default:
                                    sniprintf(buf, max_len, "%d", (value-vpBeep));
                    break;
            }
            break;
        }
        case A_PHONETIC:
            sniprintf(buf, max_len, "%s", last_state.settings.vpPhoneticSpell ? currentLanguage->on : currentLanguage->off);
            break;
        case A_MACRO_LATCH:
            sniprintf(buf, max_len, "%s", last_state.settings.macroMenuLatch ? currentLanguage->on : currentLanguage->off);
            break;
    }
    return 0;
}

#ifdef CONFIG_TETRA
int _ui_getTetraEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_tetra_num) return -1;
    sniprintf(buf, max_len, "%s", settings_tetra_items[index]);
    return 0;
}

int _ui_getTetraValueName(char *buf, uint8_t max_len, uint8_t index)
{
    bool on;

    if(index >= settings_tetra_num) return -1;
    switch(index)
    {
        case T_FOLLOW:
            on = !last_state.settings.tetraFollowOff;
            break;
        case T_JOIN:
            on = !last_state.settings.tetraJoinOff;
            break;
        case T_ROAM:
            on = !last_state.settings.tetraRoamOff;
            break;
        case T_ALARM_BEEP:
            on = !last_state.settings.tetraAlarmOff;
            break;
        case T_LAST_CALL:
            on = !last_state.settings.tetraLastCallOff;
            break;
#ifdef CONFIG_TETRA_CALLREC
        case T_SAVE_CALLS: {
            static const char *modes[CALLREC_MODES] = { NULL, "All", "Marked",
                                                        "Filter" };
            uint8_t m = last_state.settings.tetraSaveCalls;
            if (m == 0 || m >= CALLREC_MODES)
                sniprintf(buf, max_len, "%s", currentLanguage->off);
            else
                sniprintf(buf, max_len, "%s", modes[m]);
            return 0;
        }
#endif
#ifdef CONFIG_TETRA_AFC
        case T_AFC:
            on = !last_state.settings.tetraAfcOff;
            break;
#endif
        case T_SHOW_FREQ:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.tetraFreqAlways ? "Always"
                                                          : "In VFO");
            return 0;
        case T_HUNT:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.tetraHuntOff ? currentLanguage->off
                                                       : currentLanguage->on);
            return 0;
        case T_HUNT_SPAN: {
            static const char *const spans[] = { "+-5 MHz", "+-2 MHz",
                                                 "+-10 MHz" };
            uint8_t v = last_state.settings.tetraHuntSpan;
            sniprintf(buf, max_len, "%s", spans[v < 3 ? v : 0]);
            return 0;
        }
        case T_CELL_NET: {
            uint8_t h = last_state.settings.tetraCellHide;
            sniprintf(buf, max_len, "%s",
                      (h & TETRA_CELL_HIDE_NET) ? currentLanguage->off
                      : (h & TETRA_CELL_NET_MNC) ? "MNC only" : "Auto");
            return 0;
        }
        case T_CELL_COUNTRY:
            on = !(last_state.settings.tetraCellHide & TETRA_CELL_HIDE_COUNTRY);
            break;
        case T_CELL_LA:
            on = !(last_state.settings.tetraCellHide & TETRA_CELL_HIDE_LA);
            break;
        default:
            on = !last_state.settings.tetraFilterReset;
            break;
    }
    sniprintf(buf, max_len, "%s", on ? currentLanguage->on : currentLanguage->off);
    return 0;
}
#endif

#ifdef CONFIG_DMR_RX
int _ui_getDmrEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_dmr_num) return -1;
    sniprintf(buf, max_len, "%s", settings_dmr_items[index]);
    return 0;
}

int _ui_getDmrValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_dmr_num) return -1;
    switch(index)
    {
        case DMR_TIMESLOT:
            if(last_state.settings.dmrSlotFilter == 0)
                sniprintf(buf, max_len, "Both");
            else
                sniprintf(buf, max_len, "TS%u",
                          last_state.settings.dmrSlotFilter);
            break;
        case DMR_COLOUR_CODE:
            if(last_state.settings.dmrColourCode == 0)
                sniprintf(buf, max_len, "Any");
            else
                sniprintf(buf, max_len, "%u",
                          last_state.settings.dmrColourCode - 1);
            break;
#ifdef CONFIG_TETRA_CALLREC
        case DMR_SAVE_CALLS:
            sniprintf(buf, max_len, "%s",
                      (last_state.settings.saveModes & (1u << OPMODE_DMR)) ?
                          currentLanguage->on : currentLanguage->off);
            break;
#endif
#ifdef CONFIG_DMR_TX
        case DMR_TX_CC:
            sniprintf(buf, max_len, "%u",
                      dmrTx_colourCode(last_state.settings.dmrTxCc));
            break;
        case DMR_TX_SLOT:
            /* Sent only with C62_DMR_TX_TDMA_DIRECT: the simplex sync
             * carries no timeslot */
            sniprintf(buf, max_len, "TS%u",
                      last_state.settings.dmrTxSlot ? 2 : 1);
            break;
        case DMR_TX_TG:
            sniprintf(buf, max_len, "%lu", (unsigned long)
                      dmrTx_talkgroup(last_state.settings.dmrTxTg));
            break;
        case DMR_TX_ID:
            sniprintf(buf, max_len, "%lu", (unsigned long)
                      dmrTx_radioId(last_state.settings.dmrTxId));
            break;
        case DMR_POWER: {
            uint32_t p = last_state.channel.power;
            if (p % 1000 == 0)
                sniprintf(buf, max_len, "%lu W", (unsigned long)(p / 1000));
            else
                sniprintf(buf, max_len, "%lu.%lu W", (unsigned long)(p / 1000),
                          (unsigned long)(p % 1000 / 100));
            break;
        }
#endif
    }
    return 0;
}
#endif

int _ui_getBackupRestoreEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= backup_restore_num) return -1;
    sniprintf(buf, max_len, "%s", backup_restore_items[index]);
    return 0;
}

int _ui_getInfoEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= info_num) return -1;
    sniprintf(buf, max_len, "%s", info_items[index]);
    return 0;
}

int _ui_getInfoValueName(char *buf, uint8_t max_len, uint8_t index)
{
    const hwInfo_t* hwinfo = platform_getHwInfo();
    if(index >= info_num) return -1;
    switch(index)
    {
        case 0: // Git Version, without the "super62-" and "v" of the tags
        {
            const char *v = GIT_VERSION;
            if(strncmp(v, "super62-", 8) == 0)
                v += 8;
            if(v[0] == 'v' && v[1] >= '0' && v[1] <= '9')
                v++;
            sniprintf(buf, max_len, "%s", v);
            /* Beside "Version": too long, its parts after the last dash go
             * (the commits since, the build) */
            uint16_t room = CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad
                          - gfx_getTextWidth(layout.menu_font, "Version") - 8;
            char *dash;
            while(gfx_getTextWidth(layout.menu_font, buf) > room
                  && (dash = strrchr(buf, '-')) != NULL)
                *dash = '\0';
        }
            break;
        case 1: // Battery voltage
        {
            // Compute integer part and mantissa of voltage value, adding 50mV
            // to mantissa for rounding to nearest integer
            uint16_t volt  = (last_state.v_bat + 50) / 1000;
            uint16_t mvolt = ((last_state.v_bat - volt * 1000) + 50) / 100;
            sniprintf(buf, max_len, "%d.%dV", volt, mvolt);
        }
            break;
        case 2: // Battery charge
            sniprintf(buf, max_len, "%d%%", last_state.charge);
            break;
        case 3: // RSSI
            sniprintf(buf, max_len, "%"PRIi32"dBm", last_state.rssi);
            break;
        case 4: // Heap usage
            sniprintf(buf, max_len, "%dB", getHeapSize() - getCurrentFreeHeap());
            break;
        case 5: // Band
            sniprintf(buf, max_len, "%s %s", hwinfo->vhf_band ? currentLanguage->VHF : "", hwinfo->uhf_band ? currentLanguage->UHF : "");
            break;
        case 6: // VHF
            sniprintf(buf, max_len, "%d - %d", hwinfo->vhf_minFreq, hwinfo->vhf_maxFreq);
            break;
        case 7: // UHF
            sniprintf(buf, max_len, "%d - %d", hwinfo->uhf_minFreq, hwinfo->uhf_maxFreq);
            break;
        case 8: // LCD Type
            sniprintf(buf, max_len, "%d", hwinfo->hw_version);
            break;
        #ifdef PLATFORM_TTWRPLUS
        case 9: // Radio model
            strncpy(buf, sa8x8_getModel(), max_len);
            break;
        case 10: // Radio firmware version
        {
            // Get FW version string, skip the first nine chars ("sa8x8-fw/")
            uint8_t major, minor, patch, release;
            const char *fwVer = sa8x8_getFwVersion();

            sscanf(fwVer, "sa8x8-fw/v%hhu.%hhu.%hhu.r%hhu", &major, &minor, &patch, &release);
            sniprintf(buf, max_len,"v%hhu.%hhu.%hhu.r%hhu", major, minor, patch, release);
        }
            break;
        #endif
    }
    return 0;
}

int _ui_getBankName(char *buf, uint8_t max_len, uint8_t index)
{
    int result = 0;
    // First bank "All channels" is not read from flash
    if(index == 0)
    {
#ifdef CONFIG_CHLIST
#ifdef CONFIG_MEMZONE
        strncpy(buf, "All channels", max_len);
#else
        strncpy(buf, "No zone", max_len);
#endif
#else
        strncpy(buf, currentLanguage->allChannels, max_len);
#endif
    }
    else
    {
        bankHdr_t bank;
        result = cps_readBankHeader(&bank, index - 1);
        if(result != -1)
            sniprintf(buf, max_len, "%s", bank.name);
    }
    return result;
}

int _ui_getChannelName(char *buf, uint8_t max_len, uint8_t index)
{
    channel_t channel;
    int result = cps_readChannel(&channel, index);
    if(result != -1)
        sniprintf(buf, max_len, "%s", channel.name);
    return result;
}

/*
 * Menu > Channels, by mode: first the modes that have channels, then the
 * channels of the one picked. Analog is FM.
 */
static const uint8_t channelModes[] = { OPMODE_FM, OPMODE_DMR, OPMODE_M17,
                                        OPMODE_TETRA,
#ifdef CONFIG_NXDN_RX
                                        OPMODE_NXDN,
#endif
#ifdef CONFIG_P25_RX
                                        OPMODE_P25,
#endif
#ifdef CONFIG_DSTAR
                                        OPMODE_DSTAR,
#endif
#ifdef CONFIG_YSF
                                        OPMODE_YSF,
#endif
#ifdef CONFIG_DPMR
                                        OPMODE_DPMR,
#endif
                                      };
static const char *channelModeNames[] = { "Analog", "DMR", "M17", "TETRA",
#ifdef CONFIG_NXDN_RX
                                          "NXDN",
#endif
#ifdef CONFIG_P25_RX
                                          "P25",
#endif
#ifdef CONFIG_DSTAR
                                          "D-STAR",
#endif
#ifdef CONFIG_YSF
                                          "YSF",
#endif
#ifdef CONFIG_DPMR
                                          "dPMR",
#endif
                                        };
#define CHANNEL_MODES (sizeof(channelModes) / sizeof(channelModes[0]))
/* Channels looked at, at most: the list, then the saved FM channels */
#define CHANNELS_MAX 4096

/** @return the number of channels of a mode */
static int _ui_channelCountOfMode(uint8_t mode)
{
    channel_t ch;
    int count = 0;
    for (int i = 0; i < CHANNELS_MAX && cps_readChannel(&ch, i) != -1; i++)
        if (ch.mode == mode)
            count++;
    return count;
}

int _ui_channelOfMode(uint8_t mode, uint8_t n)
{
    channel_t ch;
    unsigned seen = 0;
    for (int i = 0; i < CHANNELS_MAX && cps_readChannel(&ch, i) != -1; i++) {
        if (ch.mode != mode)
            continue;
        if (seen++ == n)
            return i;
    }
    return -1;
}

int _ui_channelModeAt(uint8_t n)
{
    unsigned seen = 0;
    for (size_t m = 0; m < CHANNEL_MODES; m++) {
        if (_ui_channelCountOfMode(channelModes[m]) == 0)
            continue;
        if (seen++ == n)
            return channelModes[m];
    }
    return -1;
}

int _ui_channelModeIndex(uint8_t mode)
{
    for (uint8_t n = 0; n < CHANNEL_MODES; n++)
        if (_ui_channelModeAt(n) == (int)mode)
            return n;
    return 0;
}

static const char *_ui_channelModeName(uint8_t mode)
{
    for (size_t m = 0; m < CHANNEL_MODES; m++)
        if (channelModes[m] == mode)
            return channelModeNames[m];
    return "";
}

static int _ui_getChannelModeEntry(char *buf, uint8_t max_len, uint8_t index)
{
    int mode = _ui_channelModeAt(index);
    if (mode < 0)
        return -1;
    sniprintf(buf, max_len, "%s (%d)", _ui_channelModeName((uint8_t)mode),
              _ui_channelCountOfMode((uint8_t)mode));
    return 0;
}

/* The mode whose channels are listed, for the entry function below */
static uint8_t listedMode;

static int _ui_getChannelOfModeName(char *buf, uint8_t max_len, uint8_t index)
{
    int i = _ui_channelOfMode(listedMode, index);
    if (i < 0)
        return -1;
    /* With the number memory mode shows for it: its place in the mode */
    channel_t ch;
    if (cps_readChannel(&ch, i) == -1)
        return -1;
    sniprintf(buf, max_len, "%u  %s", (unsigned)index + 1, ch.name);
    return 0;
}

#if defined(CONFIG_CHLIST) && defined(CONFIG_DMR_RX)
/**
 * A contact of the channel list for a mode, the talkgroups transmit can
 * call: in P mode the P25 talkgroups (P25_TG), in N mode the NXDN names
 * (NXDN_ID), else the DMR contacts.
 *
 * @param mode: the mode in use.
 * @param index: 0 onwards, among that mode's.
 * @param tg: destination, the talkgroup or ID.
 * @param name: destination, its name.
 * @return false past the last one.
 */
bool _ui_contactAt(uint8_t mode, uint8_t index, uint32_t *tg,
                   const char **name)
{
    uint32_t want = (mode == OPMODE_P25)  ? CHLIST_P25_NAME :
                    (mode == OPMODE_NXDN) ? CHLIST_NXDN_NAME :
                                            0;
    uint32_t id;
    uint8_t n = 0;

    /* Talkgroups only mean something in D, N and P */
    if ((mode != OPMODE_DMR) && (mode != OPMODE_NXDN) && (mode != OPMODE_P25))
        return false;

    /* All the list's names: DMR_ID, and NXDN_ID / P25_TG by their type bits
     * (chlist_dmrContact() gives only the DMR ones) */
    for (size_t i = 0; chlist_nameAt(i, &id, name); i++) {
        if ((id & (CHLIST_P25_NAME | CHLIST_NXDN_NAME)) != want)
            continue;
        if (n++ == index) {
            *tg = (want == 0) ? (id & 0xFFFFFFu) : (id & 0xFFFFu);
            return true;
        }
    }
    return false;
}

/** @return the talkgroup transmit calls in a mode now */
static uint32_t _ui_txTalkgroup(uint8_t mode)
{
    switch (mode) {
#ifdef CONFIG_DMR_TX
        case OPMODE_DMR:
            return dmrTx_talkgroup(last_state.settings.dmrTxTg);
#endif
#ifdef CONFIG_NXDN_TX
        case OPMODE_NXDN:
            return nxdnTx_talkgroup(last_state.settings.nxdnTxTg);
#endif
#ifdef CONFIG_P25_TX
        case OPMODE_P25:
            return p25Tx_talkgroup(last_state.settings.p25TxTg);
#endif
        default:
            return 0;
    }
}
#endif

int _ui_getContactName(char *buf, uint8_t max_len, uint8_t index)
{
#if defined(CONFIG_CHLIST) && defined(CONFIG_DMR_RX)
    /* The channel list's talkgroups of the mode in use: name and number,
     * marked if transmit calls it */
    uint8_t mode = last_state.channel.mode;
    uint32_t tg;
    const char *name;
    if (!_ui_contactAt(mode, index, &tg, &name))
        return -1;
    sniprintf(buf, max_len, "%s%s  %lu", (tg == _ui_txTalkgroup(mode)) ?
              "> " : "", name, (unsigned long)tg);
    return 0;
#else
    contact_t contact;
    int result = cps_readContact(&contact, index);
    if(result != -1)
        sniprintf(buf, max_len, "%s", contact.name);
    return result;
#endif
}

void _ui_drawMenuTop(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Menu" on top bar
    _ui_title(color_white, currentLanguage->menu);
    // Print menu entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_getMenuTopEntryName);
}

void _ui_drawMenuBank(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Bank" on top bar
    _ui_title(color_white, currentLanguage->banks);
    // Print bank entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_getBankName);
}

#ifdef CONFIG_UI_TALL
/** The channels of a mode, two lines each */
static void _ui_tallChannels(uint8_t selected)
{
    static const color_t dark = { 80, 80, 80, 255 };
    const int top = 36, rowH = 43, rows = 6;
    const uint16_t count = _ui_channelCountOfMode(listedMode);
    const uint16_t first = _ui_listFirst(selected, rows, count);
    char text[MAX_ENTRY_LEN + 8];

    if (_ui_getChannelOfModeName(text, sizeof(text), selected) != -1)
        announceMenuItemIfNeeded(text, NULL, false);
    for (int r = 0; r < rows && first + r < count; r++) {
        channel_t ch;
        const int i = _ui_channelOfMode(listedMode, (uint8_t)(first + r));
        if (i < 0 || cps_readChannel(&ch, (uint16_t)i) == -1)
            break;
        const bool sel = (first + r == selected);
        const int y = top + r * rowH;
        const color_t c = sel ? color_black : color_white;
        if (sel)
            tall_selected(y, rowH, false);
        else if (r > 0 && first + r != selected + 1)
            gfxFull_rect(TALL_LEFT, y, TALL_RIGHT - TALL_LEFT, 1, tallRule);
        snprintf(text, sizeof(text), "%lu.%05lu",
                 (unsigned long)(ch.rx_frequency / 1000000),
                 (unsigned long)(ch.rx_frequency % 1000000 / 10));
        /* The last decimal only where it says something */
        if (ch.rx_frequency % 100 == 0)
            text[strlen(text) - 1] = '\0';
        gfxFull_text(TALL_RIGHT, y + 20, FULL_8PT, TEXT_ALIGN_RIGHT, c, text);
        const int w = gfxFull_width(FULL_8PT, text);
        snprintf(text, sizeof(text), "%s", ch.name);
        tall_fit(text, FULL_9PT, TALL_RIGHT - TALL_LEFT - w - 8);
        gfxFull_text(TALL_LEFT, y + 20, FULL_9PT, TEXT_ALIGN_LEFT, c, text);
        _ui_tallPieces(y + 37, &ch, sel ? &dark : NULL);
    }
    if (count > rows) {
        gfxFull_rect(TALL_W - 3, top, 3, rows * rowH, tallRule);
        gfxFull_rect(TALL_W - 3, top + rows * rowH * first / count, 3,
                     rows * rowH * rows / count, tallMuted);
    }
    _ui_drawFooter("Select", "Back");
}
#endif

void _ui_drawMenuChannel(ui_state_t* ui_state)
{
    gfx_clearScreen();
    if (ui_state->channel_mode == 0) {
        // The modes that have channels
        _ui_title(color_white, currentLanguage->channels);
        _ui_drawMenuList(ui_state->menu_selected, _ui_getChannelModeEntry);
        return;
    }
    // The channels of the mode picked
    listedMode = ui_state->channel_mode - 1;
    _ui_title(color_white, "%s %s", _ui_channelModeName(listedMode),
              currentLanguage->channels);
#ifdef CONFIG_UI_TALL
    _ui_tallChannels(ui_state->menu_selected);
#else
    _ui_drawMenuList(ui_state->menu_selected, _ui_getChannelOfModeName);
#endif
}

#ifdef UI_CALL_HISTORY
/* In ui_modes.c */
extern int _ui_historyCount(uint8_t mode);

/* Menu > Saved calls: each mode's calls; TETRA's are the calls list */
/* As historyModes in ui.c, in the order of the modes */
const uint8_t callsMenuModes[] = { OPMODE_FM, OPMODE_M17,
#ifdef CONFIG_TETRA
                                   OPMODE_TETRA,
#endif
                                   OPMODE_DMR,
#ifdef CONFIG_NXDN_RX
                                   OPMODE_NXDN,
#endif
#ifdef CONFIG_P25_RX
                                   OPMODE_P25,
#endif
                                 };
static const char *callsMenuNames[] = { "FM", "M17",
#ifdef CONFIG_TETRA
                                        "TETRA",
#endif
                                        "DMR",
#ifdef CONFIG_NXDN_RX
                                        "NXDN",
#endif
#ifdef CONFIG_P25_RX
                                        "P25",
#endif
                                      };
#define CALLS_MENU_MODES (sizeof(callsMenuModes) / sizeof(callsMenuModes[0]))

int _ui_getCallsMenuEntry(char *buf, uint8_t max_len, uint8_t index)
{
    if (index < CALLS_MENU_MODES) {
        sniprintf(buf, max_len, "%s calls (%d)", callsMenuNames[index],
                  _ui_historyCount(callsMenuModes[index]));
        return 0;
    }
    return -1;
}

void _ui_drawCallsMenu(ui_state_t *ui_state)
{
    gfx_clearScreen();
    _ui_title(color_white, "Saved calls");
    _ui_drawMenuList(ui_state->menu_selected, _ui_getCallsMenuEntry);
}
#endif

void _ui_drawMenuContacts(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Contacts" on top bar
    _ui_title(color_white, currentLanguage->contacts);
    char first[2];
    if (_ui_getContactName(first, sizeof(first), 0) < 0) {
        /* Nothing to list: say why, not a blank screen */
#if defined(CONFIG_CHLIST) && defined(CONFIG_DMR_RX)
        uint8_t mode = last_state.channel.mode;
        bool tgMode = (mode == OPMODE_DMR) || (mode == OPMODE_NXDN) ||
                      (mode == OPMODE_P25);
#else
        bool tgMode = true;
#endif
        point_t p1 = {0, (int16_t)(CONFIG_SCREEN_HEIGHT * 2 / 5)};
        point_t p2 = {0, (int16_t)(CONFIG_SCREEN_HEIGHT * 3 / 5)};
        gfx_print(p1, layout.menu_font, TEXT_ALIGN_CENTER, color_white,
                  "No talkgroups");
#ifdef CONFIG_UI_TALL
        (void) p2;
        (void) tgMode;
        gfxFull_text(TALL_W / 2, 160, FULL_8PT, TEXT_ALIGN_CENTER, tallMuted,
                     "They are for the digital");
        gfxFull_text(TALL_W / 2, 178, FULL_8PT, TEXT_ALIGN_CENTER, tallMuted,
                     "modes, not here yet");
        _ui_drawFooter(NULL, "Back");
        return;
#endif
        gfx_print(p2, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, color_grey,
                  tgMode ? "None in the channel list for this mode"
                         : "Contacts list D, N and P talkgroups");
        return;
    }
    // Print contact entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_getContactName);
}

#ifdef CONFIG_GPS
#ifdef CONFIG_UI_TALL
/** A coordinate, 1e-6 degrees, as 45.421500 N */
static void _ui_gpsText(char *buf, size_t len, int32_t v, char plus,
                        char minus)
{
    const unsigned long a = (unsigned long)labs(v);
    snprintf(buf, len, "%lu.%05lu %c", a / 1000000, a % 1000000 / 10,
             (v < 0) ? minus : plus);
}

/** The Maidenhead locator of a position, as amateurs give it: FN25dk */
static void _ui_gpsLocator(char *out, int32_t lat, int32_t lon)
{
    /* From the south pole and the date line, in 1e-6 degrees */
    uint32_t x = (uint32_t)(lon + 180000000), y = (uint32_t)(lat + 90000000);
    if (x >= 360000000u)
        x = 0;
    if (y >= 180000000u)
        y = 179999999u;
    out[0] = (char)('A' + x / 20000000);
    out[1] = (char)('A' + y / 10000000);
    out[2] = (char)('0' + x % 20000000 / 2000000);
    out[3] = (char)('0' + y % 10000000 / 1000000);
    out[4] = (char)('a' + (x % 2000000) * 3 / 250000);
    out[5] = (char)('a' + (y % 1000000) * 3 / 125000);
    out[6] = '\0';
}

void _ui_drawMenuGPS()
{
    const gps_t *g = &last_state.gps_data;
    const bool on = last_state.settings.gps_enabled;
    const bool fix = on && g->fix_quality != FIX_QUALITY_NO_FIX
                  && g->fix_quality != FIX_QUALITY_ESTIMATED;
    char t[32];

    gfx_clearScreen();
    tall_title(color_white, "GPS");
    tall_footer(on ? "Turn off" : "Turn on", "Back");
    if (!on) {
        gfxFull_text(TALL_LEFT, 80, FULL_18PT, TEXT_ALIGN_LEFT, tallMuted,
                     "Off");
        tall_wrap(108, FULL_8PT, 18, tallMuted,
                  "Turn it on to see where you are. It uses the battery "
                  "while it is on.");
        return;
    }
    if (!fix) {
        gfxFull_text(TALL_LEFT, 66, FULL_12PT, TEXT_ALIGN_LEFT, yellow_fab413,
                     "Looking for satellites");
        gfxFull_text(TALL_LEFT, 92, FULL_8PT, TEXT_ALIGN_LEFT, tallMuted,
                     "Under open sky it takes a");
        gfxFull_text(TALL_LEFT, 110, FULL_8PT, TEXT_ALIGN_LEFT, tallMuted,
                     "minute or so");
    } else {
        _ui_gpsText(t, sizeof(t), g->latitude, 'N', 'S');
        gfxFull_text(TALL_LEFT, 60, FULL_16PT, TEXT_ALIGN_LEFT, color_white,
                     t);
        _ui_gpsText(t, sizeof(t), g->longitude, 'E', 'W');
        gfxFull_text(TALL_LEFT, 88, FULL_16PT, TEXT_ALIGN_LEFT, color_white,
                     t);
        _ui_gpsLocator(t, g->latitude, g->longitude);
        gfxFull_text(TALL_LEFT, 114, FULL_10PT, TEXT_ALIGN_LEFT, tallGreen,
                     t);
        gfxFull_text(TALL_RIGHT, 114, FULL_8PT, TEXT_ALIGN_RIGHT, tallMuted,
                     "locator");
    }
    tall_rule(126);
    if (fix) {
        snprintf(t, sizeof(t), "%d m high", g->altitude);
        gfxFull_text(TALL_LEFT, 148, FULL_9PT, TEXT_ALIGN_LEFT, color_white,
                     t);
        snprintf(t, sizeof(t), "%u km/h", g->speed);
        gfxFull_text(TALL_RIGHT, 148, FULL_9PT, TEXT_ALIGN_RIGHT, color_white,
                     t);
    }
    if (g->timestamp.month != 0) {
        snprintf(t, sizeof(t), "20%02d-%02d-%02d", g->timestamp.year,
                 g->timestamp.month, g->timestamp.date);
        gfxFull_text(TALL_LEFT, 170, FULL_9PT, TEXT_ALIGN_LEFT, color_white,
                     t);
        snprintf(t, sizeof(t), "%02d:%02d:%02d UTC", g->timestamp.hour,
                 g->timestamp.minute, g->timestamp.second);
        gfxFull_text(TALL_RIGHT, 170, FULL_9PT, TEXT_ALIGN_RIGHT, color_white,
                     t);
    }
    tall_rule(182);

    /* The satellites: how strong, green for those used */
    if (g->satellites_in_view >= g->satellites_tracked)
        snprintf(t, sizeof(t), "%u used of %u seen", g->satellites_tracked,
                 g->satellites_in_view);
    else
        snprintf(t, sizeof(t), "%u satellites used", g->satellites_tracked);
    gfxFull_text(TALL_LEFT, 201, FULL_8PT, TEXT_ALIGN_LEFT, tallMuted, t);
    for (int i = 0; i < 12; i++) {
        const gpssat_t *sat = &g->satellites[i];
        const int x = TALL_LEFT + i * 19;
        if (sat->id == 0)
            continue;
        const bool used = sat->id <= 32
                       && (g->active_sats & (1u << (sat->id - 1))) != 0;
        const int h = sat->snr > 50 ? 50 : sat->snr;
        tall_box(x, 272 - h, 14, h + 1, 2, used ? tallGreen : tallMuted);
        snprintf(t, sizeof(t), "%u", sat->id);
        gfxFull_text(x + 7, 289, FULL_6PT, TEXT_ALIGN_CENTER, tallMuted, t);
    }
}
#else
void _ui_drawMenuGPS()
{
    char *fix_buf, *type_buf;
    gfx_clearScreen();
    // Print "GPS" on top bar
    _ui_title(color_white, currentLanguage->gps);
    point_t fix_pos = {layout.line2_pos.x, CONFIG_SCREEN_HEIGHT * 2 / 5};
    // Print GPS status, if no fix, hide details
    if(!last_state.gpsDetected)
        gfx_print(fix_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  color_white, currentLanguage->noGps);
    else if(!last_state.settings.gps_enabled)
        gfx_print(fix_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  color_white, currentLanguage->gpsOff);
    else if (last_state.gps_data.fix_quality == FIX_QUALITY_NO_FIX)
        gfx_print(fix_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  color_white, currentLanguage->noFix);
    else if (last_state.gps_data.fix_quality == FIX_QUALITY_ESTIMATED)
        gfx_print(fix_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  color_white, currentLanguage->fixLost);
    else
    {
        switch(last_state.gps_data.fix_quality)
        {
            case FIX_QUALITY_GPS:
                fix_buf = "GPS";
                break;
            case FIX_QUALITY_DGPS:
                fix_buf = "DGPS";
                break;
            case FIX_QUALITY_PPS:
                fix_buf = "PPS";
                break;
            case FIX_QUALITY_RTK:
            case FIX_QUALITY_RTK_FLOAT:
                fix_buf = "RTK";
                break;
            default:
                fix_buf = (char*)currentLanguage->error;
                break;
        }

        switch(last_state.gps_data.fix_type)
        {
            case FIX_TYPE_NOT_AVAIL:
                type_buf = "";
                break;
            case FIX_TYPE_2D:
                type_buf = "2D";
                break;
            case FIX_TYPE_3D:
                type_buf = "3D";
                break;
            default:
                type_buf = (char*)currentLanguage->error;
                break;
        }
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_LEFT,
                  color_white, fix_buf);

        // Convert from signed longitude, to unsigned + direction
        int32_t latitude     = abs(last_state.gps_data.latitude);
        uint8_t latitude_int = latitude / 1000000;
        int32_t latitude_dec = latitude % 1000000;
        char *direction_lat  = (last_state.gps_data.latitude < 0) ? "S     " : "N     ";

        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  color_white, direction_lat);
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_RIGHT,
                  color_white, "%d.%.6d", latitude_int, latitude_dec);
        gfx_print(layout.line2_pos, layout.top_font, TEXT_ALIGN_LEFT,
                  color_white, type_buf);

        // Convert from signed longitude, to unsigned + direction
        int32_t longitude     = abs(last_state.gps_data.longitude);
        uint8_t longitude_int = longitude / 1000000;
        int32_t longitude_dec = longitude % 1000000;
        char *direction_lon   = (last_state.gps_data.longitude < 0) ? "W     " : "E     ";

        gfx_print(layout.line2_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  color_white, direction_lon);
        gfx_print(layout.line2_pos, layout.top_font, TEXT_ALIGN_RIGHT,
                  color_white, "%d.%.6d", longitude_int, longitude_dec);
        gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                  color_white, "S %dkm/h  A %dm",
                  last_state.gps_data.speed,
                  last_state.gps_data.altitude);
    }
    // Draw compass
    point_t compass_pos = {layout.horizontal_pad * 2, CONFIG_SCREEN_HEIGHT / 2};
    gfx_drawGPScompass(compass_pos,
                       CONFIG_SCREEN_WIDTH / 9 + 2,
                       last_state.gps_data.tmg_true,
                       last_state.gps_data.fix_quality != 0 &&
                       last_state.gps_data.fix_quality != 6);
    // Draw satellites bar graph
    point_t bar_pos = {layout.line3_large_pos.x + CONFIG_SCREEN_WIDTH * 1 / 3, CONFIG_SCREEN_HEIGHT / 2};
    gfx_drawGPSgraph(bar_pos,
                     (CONFIG_SCREEN_WIDTH * 2 / 3) - layout.horizontal_pad,
                     CONFIG_SCREEN_HEIGHT / 3,
                     last_state.gps_data.satellites,
                     last_state.gps_data.active_sats);
}
#endif
#endif

void _ui_drawMenuSettings(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Settings" on top bar
    _ui_title(color_white, currentLanguage->settings);
    // Print menu entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_getSettingsEntryName);
}

void _ui_drawMenuBackupRestore(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Backup & Restore" on top bar
    _ui_title(color_white, currentLanguage->backupAndRestore);
    // Print menu entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_getBackupRestoreEntryName);
}

#ifdef CONFIG_CHLIST_EDIT
static int _ui_getProgramEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= programming_num) return -1;
    sniprintf(buf, max_len, "%s", programming_items[index]);
    return 0;
}

void _ui_drawMenuProgram(ui_state_t* ui_state)
{
    gfx_clearScreen();
    _ui_title(color_white, "Programming");
    _ui_drawMenuList(ui_state->menu_selected, _ui_getProgramEntryName);
}
#endif

#ifdef UI_TOOLS
static int _ui_getToolsEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= TL_NUM) return -1;
    sniprintf(buf, max_len, "%s", tools_items[index]);
    return 0;
}

void _ui_drawMenuTools(ui_state_t* ui_state)
{
    gfx_clearScreen();
    _ui_title(color_white, "Tools");
    _ui_drawMenuList(ui_state->menu_selected, _ui_getToolsEntryName);
}
#endif

void _ui_drawMenuBackup(ui_state_t* ui_state)
{
    (void) ui_state;

    gfx_clearScreen();
    // Print "Flash Backup" on top bar
    _ui_title(color_white, currentLanguage->flashBackup);
    // Print backup message
    point_t line = layout.line2_pos;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->connectToRTXTool);
    line.y += 18;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->toBackupFlashAnd);
    line.y += 18;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->pressPTTToStart);

   if (!platform_getPttStatus())
        return;

    state.devStatus     = DATATRANSFER;
    state.backup_eflash = true;
}

void _ui_drawMenuRestore(ui_state_t* ui_state)
{
    (void) ui_state;

    gfx_clearScreen();
    // Print "Flash Restore" on top bar
    _ui_title(color_white, currentLanguage->flashRestore);
    // Print backup message
    point_t line = layout.line2_pos;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->connectToRTXTool);
    line.y += 18;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->toRestoreFlashAnd);
    line.y += 18;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->pressPTTToStart);

    if (!platform_getPttStatus())
        return;

    state.devStatus      = DATATRANSFER;
    state.restore_eflash = true;
}

void _ui_drawMenuInfo(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Info" on top bar
    _ui_title(color_white, currentLanguage->info);
    // Print menu entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getInfoEntryName,
                           _ui_getInfoValueName);
}

#if defined(CONFIG_VOX) && defined(CONFIG_MIC_TEST)
#ifndef CONFIG_MIC_GAIN
#define CONFIG_MIC_GAIN 1
#endif

static const color_t micMuted = { 150, 150, 150, 255 };
static const color_t micPass = { 60, 230, 90, 255 };
static const color_t micFail = { 240, 60, 50, 255 };
static const color_t micMark = { 255, 191, 0, 255 };

static uint8_t micTestPeak;      /* The highest level since the reset */
static uint32_t micTestPeakAt;   /* When it was reached, ms */

/** Clear the held peak */
void _ui_micTestReset(void)
{
    micTestPeak = 0;
    micTestPeakAt = 0;
}

/**
 * Menu > Mic test: the microphone level as it is captured, a held peak, and
 * the point where M17's gain (CONFIG_MIC_GAIN) runs out of 16 bits: speech
 * louder than that is clipped.
 */
void _ui_drawMicTest(ui_state_t* ui_state)
{
    (void)ui_state;
    const uint16_t pad = layout.horizontal_pad;
    const uint16_t barW = CONFIG_SCREEN_WIDTH - 2 * pad;
    const uint16_t barY = 40;
    const uint16_t barH = 16;
    uint8_t level = platform_getMicLevel();       /* Peak / 128, 0 to 255 */
    uint32_t now = getTick();

    /* The held peak drops back to the level after 3 s without a higher one */
    if(level >= micTestPeak || (now - micTestPeakAt) > 3000)
    {
        micTestPeak = level;
        micTestPeakAt = now;
    }

    const unsigned clip = 255u / CONFIG_MIC_GAIN;  /* M17's full scale */
    bool tooLoud = micTestPeak >= clip && clip < 250;

    gfx_clearScreen();
    _ui_title(color_white, "Mic test");

    /* The bar: green up to the clip point, red above, the held peak a tick */
    gfx_drawRect((point_t){ pad, barY }, barW, barH, micMuted, false);
    uint16_t fill = (uint16_t)((uint32_t)level * (barW - 2) / 255);
    uint16_t clipX = (uint16_t)((uint32_t)clip * (barW - 2) / 255);
    uint16_t okW = (fill < clipX) ? fill : clipX;
    if(okW > 0)
        gfx_drawRect((point_t){ (uint16_t)(pad + 1), (uint16_t)(barY + 1) },
                     okW, barH - 2, micPass, true);
    if(fill > clipX)
        gfx_drawRect((point_t){ (uint16_t)(pad + 1 + clipX),
                                (uint16_t)(barY + 1) },
                     (uint16_t)(fill - clipX), barH - 2, micFail, true);
    if(clip < 250)
        gfx_drawRect((point_t){ (uint16_t)(pad + 1 + clipX),
                                (uint16_t)(barY - 3) },
                     1, barH + 6, micMark, true);
    uint16_t peakX = (uint16_t)((uint32_t)micTestPeak * (barW - 2) / 255);
    gfx_drawRect((point_t){ (uint16_t)(pad + 1 + peakX), (uint16_t)(barY - 3) },
                 2, 3, color_white, true);

    /* The numbers: percent of full scale */
    gfx_print((point_t){ pad, 72 }, FONT_SIZE_8PT, TEXT_ALIGN_LEFT,
              color_white, "Level %u%%", (unsigned)level * 100u / 255u);
    gfx_print((point_t){ pad, 72 }, /* Right aligned: x is the margin */
              FONT_SIZE_8PT, TEXT_ALIGN_RIGHT, tooLoud ? micFail : color_white,
              "Peak %u%%", (unsigned)micTestPeak * 100u / 255u);

    /* The verdict on the peak: too quiet, good or clipped */
    const char *verdict = "Speak into the microphone";
    color_t vc = micMuted;
    if(micTestPeak >= clip && clip < 250)
    {
        verdict = "Loud for M17";
        vc = micFail;
    }
    else if(micTestPeak >= 6)
    {
        verdict = "Good";
        vc = micPass;
    }
    else if(micTestPeak > 0)
    {
        verdict = "Too quiet";
        vc = micMark;
    }
    gfx_print((point_t){ (uint16_t)(CONFIG_SCREEN_WIDTH / 2), 90 },
              FONT_SIZE_8PT, TEXT_ALIGN_CENTER, vc, "%s", verdict);

    if(clip < 250)
        gfx_print((point_t){ (uint16_t)(CONFIG_SCREEN_WIDTH / 2), 104 },
                  FONT_SIZE_6PT, TEXT_ALIGN_CENTER, micMuted,
                  "M17 limits above %u%%", clip * 100u / 255u);

    _ui_drawFooter("Clear peak", "Back");
}
#endif

#ifdef CONFIG_UI_TALL
void _ui_drawMenuAbout(ui_state_t* ui_state)
{
    /* As the start screen: the name, version, author and website; under a
     * rule the credits, which up and down scroll */
    static const color_t red = { 240, 64, 56, 255 };
    static const color_t site = { 255, 150, 140, 255 };
    static const char *const head[] = { "C62 & TETRA", "SP5WWP", "OpenRTX" };
    const uint8_t first = 6; /* Of authors[] */
    const uint8_t total = 3 + (author_num - first), rows = 7;
    char ver[32] = "";

    gfx_clearScreen();
    tall_title(color_white, "About");
    gfxFull_text(TALL_LEFT, 74, FULL_18PT, TEXT_ALIGN_LEFT, red, "Super");
    gfxFull_text(TALL_LEFT + gfxFull_width(FULL_18PT, "Super"), 74, FULL_18PT,
                 TEXT_ALIGN_LEFT, color_white, CONFIG_SPLASH_NUMBER);
#ifdef GIT_VERSION
    snprintf(ver, sizeof(ver), "%s", GIT_VERSION);
    tall_fit(ver, FULL_8PT, TALL_RIGHT - TALL_LEFT);
#endif
    gfxFull_text(TALL_LEFT, 96, FULL_8PT, TEXT_ALIGN_LEFT, tallMuted, ver);
    gfxFull_text(TALL_LEFT, 122, FULL_9PT, TEXT_ALIGN_LEFT, color_white,
                 "Jackson Zhou");
    gfxFull_text(TALL_RIGHT, 122, FULL_9PT, TEXT_ALIGN_RIGHT, site,
                 "jkzhou.ca");
    tall_rule(136);

    uint8_t top = ui_state->menu_selected;
    if (top + rows > total)
        top = total - rows;
    ui_state->menu_selected = top;
    for (uint8_t r = 0; r < rows; r++) {
        const uint8_t i = top + r;
        gfxFull_text(TALL_LEFT, 158 + r * 20, FULL_8PT, TEXT_ALIGN_LEFT,
                     (i == 0 || i == 2) ? tallMuted : color_white,
                     (i < 3) ? head[i] : authors[first + i - 3]);
    }
    tall_footer(NULL, "Back");
    tall_footerCentre((top + rows < total) ? "Down: more" : "Up");
}
#else
void _ui_drawMenuAbout(ui_state_t* ui_state)
{
    gfx_clearScreen();
#if defined(CONFIG_UI_STATUS_BAR) \
    && (defined(CONFIG_TETRA) || defined(PLATFORM_RT950))
    {
        /* As the splash: the badge, the name, version, website and author;
         * under a rule, the credits, which up and down scroll */
        static const color_t red = { 240, 64, 56, 255 };
        static const color_t site = { 255, 150, 140, 255 };
        static const color_t grey = { 130, 130, 140, 255 };
        const uint16_t pad = layout.horizontal_pad;
        const uint16_t left = pad;
        uint16_t y = 24;
        uint16_t w1 = gfx_getTextWidth(FONT_SIZE_12PT, "Super");
        gfx_print((point_t){ left, y }, FONT_SIZE_12PT, TEXT_ALIGN_LEFT, red,
                  "Super");
        gfx_print((point_t){ (uint16_t)(left + w1), y }, FONT_SIZE_12PT,
                  TEXT_ALIGN_LEFT, color_white, CONFIG_SPLASH_NUMBER);
#ifdef GIT_VERSION
        {
            const char *gv = GIT_VERSION;
            if (strncmp(gv, "super62-", 8) == 0)
                gv += 8;
            char ver[24];
            snprintf(ver, sizeof(ver), "%s", gv);
            char *dash;
            while (gfx_getTextWidth(FONT_SIZE_6PT, ver)
                       > CONFIG_SCREEN_WIDTH - left - pad
                   && (dash = strrchr(ver, '-')) != NULL)
                *dash = '\0';
            gfx_print((point_t){ left, 38 }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT,
                      grey, "%s", ver);
        }
#endif
        gfx_drawRect((point_t){ pad, 46 }, CONFIG_SCREEN_WIDTH - 2 * pad, 1,
                     color_grey, true);
        uint16_t wn = gfx_getTextWidth(FONT_SIZE_6PT, "Jackson Zhou  ");
        gfx_print((point_t){ pad, 58 }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT,
                  color_white, "Jackson Zhou");
        gfx_print((point_t){ (uint16_t)(pad + wn), 58 }, FONT_SIZE_6PT,
                  TEXT_ALIGN_LEFT, site, "jkzhou.ca");

        /* The credits: the C62's, then OpenRTX's team (authors[] from 5) */
        static const char *const head[] = { "C62 & TETRA", "SP5WWP",
                                            "OpenRTX" };
        const uint8_t first = 6;
        const uint8_t total = 3 + (author_num - first);
        const uint8_t rows = 5;
        uint8_t top = ui_state->menu_selected;
        if (top + rows > total)
            top = total - rows;
        ui_state->menu_selected = top;
        y = 72;
        for (uint8_t r = 0; r < rows; r++) {
            uint8_t i = top + r;
            bool label = (i == 0) || (i == 2);
            const char *t = (i < 3) ? head[i] : authors[first + i - 3];
            gfx_print((point_t){ pad, y }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT,
                      label ? grey : color_white, "%s", t);
            y += 11;
        }
        if (total > rows)
            gfx_print((point_t){ pad, (uint16_t)(y - 11) }, FONT_SIZE_6PT,
                      TEXT_ALIGN_RIGHT, grey, "%s",
                      (top + rows < total) ? "more v" : "^");
        return;
    }
#endif

    point_t logo_pos;
    if(CONFIG_SCREEN_HEIGHT >= 100)
    {
        logo_pos.x = 0;
        logo_pos.y = CONFIG_SCREEN_HEIGHT / 5;
#ifdef CONFIG_SPLASH_LOGO
        // The firmware's own logo, as on the start screen
        gfx_print(logo_pos, FONT_SIZE_12PT, TEXT_ALIGN_CENTER, yellow_fab413,
                  CONFIG_SPLASH_LOGO);
#else
        gfx_print(logo_pos, FONT_SIZE_12PT, TEXT_ALIGN_CENTER, yellow_fab413,
                  "O P N\nR T X");
#endif
    }
    else
    {
        logo_pos.x = layout.horizontal_pad;
        logo_pos.y = layout.line3_large_h;
        gfx_print(logo_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  yellow_fab413, currentLanguage->openRTX);
    }

    point_t pos = {CONFIG_SCREEN_WIDTH / 7, CONFIG_SCREEN_HEIGHT - (layout.menu_h * 3) - 5};
    uint8_t entries_in_screen = (CONFIG_SCREEN_HEIGHT - 1 - pos.y) / layout.menu_h + 1;
    uint8_t max_scroll = author_num - entries_in_screen;

    if(ui_state->menu_selected >= max_scroll)
        ui_state->menu_selected = max_scroll;

    for(uint8_t item = 0; item < entries_in_screen; item++)
    {
        uint8_t elem = ui_state->menu_selected + item;
        gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT, color_white, authors[elem]);
        pos.y += layout.menu_h;
    }
}
#endif

void _ui_drawSettingsDisplay(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Display" on top bar
    _ui_title(color_white, currentLanguage->display);
    // Print display settings entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getDisplayEntryName,
                           _ui_getDisplayValueName);
}

#ifdef CONFIG_GPS
void _ui_drawSettingsGPS(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "GPS Settings" on top bar
    _ui_title(color_white, currentLanguage->gpsSettings);
    // Print display settings entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_getSettingsGPSEntryName,
                          _ui_getSettingsGPSValueName);
}
#endif

#if defined(CONFIG_RTC) && defined(CONFIG_UI_TALL)
void _ui_drawSettingsTimeDate()
{
    char t[16];

    gfx_clearScreen();
    tall_title(color_white, currentLanguage->timeAndDate);
    tall_footer("Set", "Back");
    if (last_state.time.year == 0) {
        gfxFull_text(TALL_LEFT, 80, FULL_18PT, TEXT_ALIGN_LEFT, tallMuted,
                     "Not known");
    } else {
        const datetime_t local = utcToLocalTime(
            last_state.time, last_state.settings.utc_timezone);
        snprintf(t, sizeof(t), "%02d:%02d:%02d", local.hour, local.minute,
                 local.second);
        gfxFull_text(TALL_LEFT, 84, FULL_24PT, TEXT_ALIGN_LEFT, color_white, t);
        snprintf(t, sizeof(t), "%02d/%02d/20%02d", local.date, local.month,
                 local.year);
        gfxFull_text(TALL_LEFT, 114, FULL_12PT, TEXT_ALIGN_LEFT, color_white,
                     t);
    }
    tall_wrap(144, FULL_8PT, 18, tallMuted,
              "This radio has no clock of its own. It asks the GPS each time "
              "it is switched on, or press OK to type it in. Your time zone "
              "is in Settings, GPS.");
}

void _ui_drawSettingsTimeDateSet(ui_state_t *ui_state)
{
    /* The digits typed so far in the date, day first, and the time */
    static char typed[] = "__/__/20__  __:__";
    static const uint8_t places[] = { 0, 1, 3, 4, 8, 9, 12, 13, 15, 16 };
    const uint8_t n = ui_state->input_position;

    for (uint8_t i = n; i < sizeof(places); i++)
        typed[places[i]] = '_';
    if (n > 0 && n <= sizeof(places))
        typed[places[n - 1]] = (char)('0' + ui_state->input_number);

    gfx_clearScreen();
    tall_title(color_white, currentLanguage->timeAndDate);
    tall_footer(n >= sizeof(places) ? "Save" : NULL, "Back");
    char part[12];
    snprintf(part, sizeof(part), "%.10s", typed);
    gfxFull_text(TALL_LEFT, 80, FULL_18PT, TEXT_ALIGN_LEFT, color_white, part);
    gfxFull_text(TALL_LEFT, 122, FULL_18PT, TEXT_ALIGN_LEFT, color_white,
                 typed + 12);
    tall_wrap(152, FULL_8PT, 18, tallMuted,
              "Day, month and year, then the hour and minute.");
}
#elif defined(CONFIG_RTC)
void _ui_drawSettingsTimeDate()
{
    gfx_clearScreen();
    datetime_t local_time = utcToLocalTime(last_state.time,
                                           last_state.settings.utc_timezone);
    // Print "Time&Date" on top bar
    _ui_title(color_white, currentLanguage->timeAndDate);
    // Print current time and date
    gfx_print(layout.line2_pos, layout.input_font, TEXT_ALIGN_CENTER,
              color_white, "%02d/%02d/%02d",
              local_time.date, local_time.month, local_time.year);
    gfx_print(layout.line3_large_pos, layout.input_font, TEXT_ALIGN_CENTER,
              color_white, "%02d:%02d:%02d",
              local_time.hour, local_time.minute, local_time.second);
}

void _ui_drawSettingsTimeDateSet(ui_state_t* ui_state)
{
    (void) last_state;

    gfx_clearScreen();
    // Print "Time&Date" on top bar
    _ui_title(color_white, currentLanguage->timeAndDate);
    if(ui_state->input_position <= 0)
    {
        strcpy(ui_state->new_date_buf, "__/__/__");
        strcpy(ui_state->new_time_buf, "__:__:00");
    }
    else
    {
        char input_char = ui_state->input_number + '0';
        // Insert date digit
        if(ui_state->input_position <= 6)
        {
            uint8_t pos = ui_state->input_position -1;
            // Skip "/"
            if(ui_state->input_position > 2) pos += 1;
            if(ui_state->input_position > 4) pos += 1;
            ui_state->new_date_buf[pos] = input_char;
        }
        // Insert time digit
        else
        {
            uint8_t pos = ui_state->input_position -7;
            // Skip ":"
            if(ui_state->input_position > 8) pos += 1;
            ui_state->new_time_buf[pos] = input_char;
        }
    }
    gfx_print(layout.line2_pos, layout.input_font, TEXT_ALIGN_CENTER,
              color_white, ui_state->new_date_buf);
    gfx_print(layout.line3_large_pos, layout.input_font, TEXT_ALIGN_CENTER,
              color_white, ui_state->new_time_buf);
}
#endif

#ifdef CONFIG_M17
void _ui_drawSettingsM17(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "M17 Settings" on top bar
    _ui_title(color_white, currentLanguage->m17settings);
    if((ui_state->edit_meta_text) && (ui_state->menu_selected == M17_METATEXT))
    {
        const uint8_t BOX_PAD = 2;
        uint16_t rect_width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
        uint16_t rect_height = (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h))/2;
        point_t rect_origin = {(CONFIG_SCREEN_WIDTH - rect_width) / 2,
            (CONFIG_SCREEN_HEIGHT - rect_height) / 2};

        gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                    layout.horizontal_pad, layout.menu_font,
                    TEXT_ALIGN_LEFT, color_white, currentLanguage->metaText);
        _ui_typeBox(rect_origin, rect_width, rect_height);

        // Print the M17 meta text being typed inside the box, shifted up so
        // that the character being edited stays visible once the text grows
        // past the bottom of the box. Left alignment is required: the scroll
        // offset is computed from the same wrap decisions gfx_measureText()
        // makes, and those only match the rendered layout for left-aligned
        // text.
        uint8_t font_h    = gfx_getFontHeight(layout.message_font);
        int16_t text_x    = rect_origin.x + BOX_PAD;
        uint16_t max_x    = rect_origin.x + rect_width - BOX_PAD;
        int16_t clip_top  = rect_origin.y + 1;
        int16_t clip_bot  = rect_origin.y + rect_height - 1;
        int16_t scroll    = gfx_scrollOffsetForCursor(layout.message_font,
                                ui_state->new_meta_text,
                                ui_state->input_position, text_x, max_x,
                                clip_bot - clip_top);
        point_t text_start = {text_x, clip_top + font_h - scroll};

        gfx_printBufferClipped(text_start, layout.message_font, TEXT_ALIGN_LEFT,
                               color_white, ui_state->new_meta_text, max_x,
                               clip_top, clip_bot);
        ui_drawTypingCursorBox(ui_state, layout.message_font,
                               ui_state->new_meta_text, text_start, max_x,
                               clip_top, clip_bot);
    }
    else
    {
        _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getM17EntryName,
                              _ui_getM17ValueName);
    }
}
#endif

void _ui_drawSettingsFM(ui_state_t* ui_state)
{
    gfx_clearScreen();
#ifdef CONFIG_UI_TALL
    if(ui_state->edit_mode && (ui_state->menu_selected == FM_SQUELCH))
    {
        tall_title(color_white, "Squelch");
        tall_squelch(last_state.settings.sqlLevel, last_state.rssi);
        _ui_drawFooter("Set", "Back");
        return;
    }
#endif
    // Print "FM Settings" on top bar
    _ui_title(color_white,
              currentLanguage->fm);
    // Print FM settings entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getFMEntryName,
                          _ui_getFMValueName);
}

void _ui_drawSettingsAccessibility(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Accessibility" on top bar
    _ui_title(color_white, currentLanguage->accessibility);
    // Print accessibility settings entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getAccessibilityEntryName,
                           _ui_getAccessibilityValueName);
}

#if defined(CONFIG_TETRA) || defined(CONFIG_SCAN)
/** "422.68750" */
static void _ui_fullMhz(char *buf, size_t len, uint32_t hz)
{
    snprintf(buf, len, "%lu.%05lu", (unsigned long)(hz / 1000000),
             (unsigned long)(hz % 1000000 / 10));
}

/** "412.0", "422.6875": MHz with the decimals it has, one at least */
void _ui_shortMhz(char *buf, size_t len, uint32_t hz)
{
    _ui_fullMhz(buf, len, hz);
    size_t n = strlen(buf);
    while (n > 2 && buf[n - 1] == '0' && buf[n - 2] != '.')
        buf[--n] = '\0';
}

/** "45 s", "2.5 min" */
static void _ui_timeText(char *buf, size_t len, unsigned s)
{
    if (s < 100)
        snprintf(buf, len, "%u s", s);
    else
        snprintf(buf, len, "%u.%u min", s / 60, s % 60 / 6);
}

/**
 * A row of a list with frequencies in it, their last digits small.
 *
 * @param name, value: MAX_ENTRY_LEN long.
 * @param digits: typed so far, MHz first, the row in an outline; NULL when
 * not being typed.
 */
static void _ui_drawFreqRow(point_t pos, uint16_t rowH, char *name,
                            char *value, bool selected, const char *digits)
{
    color_t color = color_white;

    if (selected) {
        point_t box = { 0, (uint16_t)(pos.y - rowH + 3) };
        if (digits == NULL)
            color = color_black;
        small_selected(box, rowH, color_white, digits == NULL);
        if (digits == NULL)
            announceMenuItemIfNeeded(name, value, false);
    }
    if (digits != NULL) {
        if (strlen(digits) > 3)
            snprintf(value, MAX_ENTRY_LEN, "%.3s.%s_", digits, digits + 3);
        else
            snprintf(value, MAX_ENTRY_LEN, "%s_", digits);
    }
    size_t n = strlen(value);
    if (digits == NULL && n >= 9 && value[n - 6] == '.') {
        /* The two last digits a size smaller, as on the main screens */
        fontSize_t tail = (fontSize_t)(layout.menu_font - 1);
        uint16_t w = _ui_menuTextWidth(tail, value + n - 2);
        gfx_print(pos, tail, TEXT_ALIGN_RIGHT, color, "%s", value + n - 2);
        value[n - 2] = '\0';
        w += _ui_menuTextWidth(layout.menu_font, value) + 1;
        point_t at = { (uint16_t)(CONFIG_SCREEN_WIDTH - layout.horizontal_pad
                                  - w), pos.y };
        gfx_print(at, layout.menu_font, TEXT_ALIGN_LEFT, color, "%s", value);
        value[0] = '\0';
    }
    _ui_printNameValue(pos, color, name, value);
}
#endif

#ifdef CONFIG_SCAN
/** A mode's name as the status bar has it, "" if there is none */
static const char *_ui_modeShort(uint8_t mode)
{
    static const char *const names[] = { "",     "FM",  "DMR",    "M17", "TETRA",
                                         "NXDN", "P25", "D-STAR", "YSF", "dPMR" };
    return (mode < sizeof(names) / sizeof(names[0])) ? names[mode] : "";
}

/** The line under the rows of RANGE_SETUP: what the one selected does */
static void _ui_rangeHelp(const struct rangeSetup *r, char *buf, size_t len)
{
    char a[12], b[12];

    switch (r->row) {
        case RS_START:
            _ui_shortMhz(a, sizeof(a), r->lo);
            _ui_shortMhz(b, sizeof(b), r->hi);
            snprintf(buf, len, "%s%s-%s MHz",
                     (r->copy && !r->sweeps) ? "Only " : "", a, b);
            break;
        case RS_STEP:
            snprintf(buf, len, (r->typing != 0) ? "Up and down change it"
                                                : "Between two channels");
            break;
        case RS_ALL:
            snprintf(buf, len, "%s",
                     !r->copy  ? "18-600 MHz, less FM radio" :
                     r->sweeps ? "18-600, this band first" :
                                 "Any frequency heard");
            break;
        case RS_CHANNELS:
            snprintf(buf, len, "%s", (r->zone != NULL) ?
                                         "Every channel of the zone" :
                                         "Your saved channels");
            break;
        case RS_MODE:
            snprintf(buf, len, (r->typing != 0) ? "Up and down change it"
                                                : "For range and all");
            break;
        case RS_RESUME: {
            static const char *const what[] = { "On when the signal ends",
                                                "On after 5 seconds",
                                                "The scan ends there" };
            uint8_t v = last_state.settings.scanResume;
            snprintf(buf, len, "%s", what[(v < SCAN_RESUME_NUM) ? v : 0]);
            break;
        }
        case RS_FOUND:
            snprintf(buf, len, "Where the scan stopped");
            break;
        default:
            snprintf(buf, len, "Type MHz, 0: band edge");
            break;
    }
}

#ifdef CONFIG_UI_TALL
/* The screen being drawn: tall_list() asks for its rows one by one */
static const ui_state_t *rangeUi;

/** Fast copy has no step */
static uint8_t _ui_rangeTallRow(uint8_t index)
{
    return (rangeUi->range.copy && index >= RS_STEP) ? (uint8_t)(index + 1)
                                                     : index;
}

static int _ui_getRangeName(char *buf, uint8_t max_len, uint8_t index)
{
    const struct rangeSetup *r = &rangeUi->range;
    const char *const names[RS_ROWS] = {
        [RS_START] = !r->copy  ? "Scan range" :
                     r->sweeps ? "Search range" : "Read in range",
        [RS_FROM] = "From",
        [RS_TO] = "To",
        [RS_STEP] = "Step",
        [RS_ALL] = !r->copy  ? "Scan all" :
                   r->sweeps ? "Search all" : "Read anywhere",
        [RS_CHANNELS] = (r->zone != NULL) ? "Scan zone" : "Scan channels",
        [RS_MODE] = "Mode",
        [RS_RESUME] = "On signal",
        [RS_FOUND] = "Found",
    };
    const uint8_t row = _ui_rangeTallRow(index);
    if (row > (r->copy ? RS_ALL : RS_FOUND))
        return -1;
    snprintf(buf, max_len, "%s", names[row]);
    return 0;
}

static int _ui_getRangeValue(char *buf, uint8_t max_len, uint8_t index)
{
    static const char *const resume[] = { "Carrier", "Time", "Stop" };
    const struct rangeSetup *r = &rangeUi->range;
    const uint8_t row = _ui_rangeTallRow(index);
    char khz[12];

    buf[0] = '\0';
    switch (row) {
        case RS_START:
            if (r->ms != 0)
                _ui_timeText(buf, max_len, r->ms / 1000 + 1);
            break;
        case RS_FROM:
        case RS_TO:
            if (r->typing != row)
                _ui_fullMhz(buf, max_len, (row == RS_FROM) ? r->lo : r->hi);
            else if (strlen(r->digits) > 3)
                snprintf(buf, max_len, "%.3s.%s_", r->digits, r->digits + 3);
            else
                snprintf(buf, max_len, "%s_", r->digits);
            break;
        case RS_STEP:
            freq_stepKhz(khz, sizeof(khz), r->step);
            snprintf(buf, max_len, "%s%s kHz", r->vfoStep ? "VFO " : "", khz);
            break;
        case RS_ALL:
            if (r->allMs != 0)
                _ui_timeText(buf, max_len, r->allMs / 1000 + 1);
            break;
        case RS_CHANNELS:
            if (r->zone != NULL)
                snprintf(buf, max_len, "%s", r->zone);
            break;
        case RS_MODE:
            snprintf(buf, max_len, "%s", _ui_modeShort(r->mode));
            break;
        case RS_RESUME: {
            const uint8_t v = last_state.settings.scanResume;
            snprintf(buf, max_len, "%s", resume[(v < SCAN_RESUME_NUM) ? v : 0]);
            break;
        }
        case RS_FOUND:
            snprintf(buf, max_len, "%u", (unsigned)rangeUi->found.n);
            break;
        default:
            break;
    }
    return 0;
}

/** From where to where, before a VFO scan or a fast copy (keys: ui.c
 * _ui_rangeKeys()) */
void _ui_drawRangeSetup(ui_state_t *ui_state)
{
    const struct rangeSetup *r = &ui_state->range;
    char name[MAX_ENTRY_LEN], value[MAX_ENTRY_LEN], help[48];
    uint8_t sel = r->row;

    if (r->copy && sel > RS_STEP)
        sel--;
    rangeUi = ui_state;
    gfx_clearScreen();
    if (r->copy) {
        snprintf(name, sizeof(name), "%s fast copy",
                 _ui_modeShort(last_state.channel.mode));
        tall_title(color_white, name);
    } else {
        tall_title(color_white, "Scan");
    }
    tall_list(sel, _ui_getRangeName, _ui_getRangeValue,
              r->typing != 0 && r->typing == r->row);
    if (r->typing == 0) {
        _ui_getRangeName(name, sizeof(name), sel);
        _ui_getRangeValue(value, sizeof(value), sel);
        announceMenuItemIfNeeded(name, value, false);
    }

    /* Under them, or why it cannot start or did not take what was typed */
    const char *no = (r->typing != 0)     ? NULL :
                     (r->refused != NULL) ? r->refused :
                     (r->row < RS_ALL)    ? r->wrong :
                                            NULL;
    if (no == NULL)
        _ui_rangeHelp(r, help, sizeof(help));
    tall_rule(TALL_NOTE_Y);
    tall_wrap(TALL_NOTE_Y + 18, FULL_8PT, 18,
              (no != NULL) ? yellow_fab413 : tallMuted,
              (no != NULL) ? no : help);
    if (r->typing != 0)
        tall_footer("Set", (r->typing == RS_FROM || r->typing == RS_TO)
                               ? "Cancel" : NULL);
    else
        tall_footer((r->row == RS_START || r->row == RS_ALL
                     || r->row == RS_CHANNELS) ? "Start" :
                    (r->row == RS_FOUND)       ? "Open" :
                                                 "Change",
                    "Back");
}
#else
/**
 * From where to where, before a VFO scan or a fast copy (keys: ui.c
 * _ui_rangeKey()).
 */
void _ui_drawRangeSetup(ui_state_t *ui_state)
{
    static const color_t muted = { 150, 150, 150, 255 };
    static const color_t warn = { 255, 191, 0, 255 };
    const struct rangeSetup *r = &ui_state->range;
    point_t pos;
    uint16_t rowH;
    uint8_t fit;

    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color_white,
              r->copy ? "Fast copy" : "Scan");
    _ui_listRows(&pos, &rowH, &fit);
    if (!r->copy) {
        /* Six rows and the line under them */
        pos.y -= 2;
        rowH = 13;
    }

    /* Fast copy has the first ones only; the scan's go through a window */
    uint8_t first = r->copy ? 0 : (uint8_t)_ui_listFirst(r->row, 6, RS_ROWS);
    uint8_t last = r->copy ? RS_ALL : (uint8_t)(first + 5);
    for (uint8_t row = first; row <= last; row++) {
        char name[MAX_ENTRY_LEN] = "", value[MAX_ENTRY_LEN] = "", khz[12];
        const char *typed = NULL;

        switch (row) {
            case RS_START:
                snprintf(name, sizeof(name), "%s",
                         !r->copy  ? "Scan range" :
                         r->sweeps ? "Search range" : "Read in range");
                if (r->ms != 0)
                    _ui_timeText(value, sizeof(value), r->ms / 1000 + 1);
                break;
            case RS_FROM:
            case RS_TO:
                snprintf(name, sizeof(name), "%s",
                         (row == RS_FROM) ? "  From" : "  To");
                _ui_fullMhz(value, sizeof(value),
                            (row == RS_FROM) ? r->lo : r->hi);
                break;
            case RS_STEP:
                if (r->copy)
                    continue;
                snprintf(name, sizeof(name), "  Step");
                freq_stepKhz(khz, sizeof(khz), r->step);
                snprintf(value, sizeof(value), "%s%s kHz",
                         r->vfoStep ? "VFO " : "", khz);
                break;
            case RS_CHANNELS:
                snprintf(name, sizeof(name), "%s",
                         (r->zone != NULL) ? "Scan zone" : "Scan channels");
                if (r->zone != NULL)
                    snprintf(value, sizeof(value), "%.9s", r->zone);
                break;
            case RS_MODE:
                snprintf(name, sizeof(name), "Mode");
                snprintf(value, sizeof(value), "%s", _ui_modeShort(r->mode));
                break;
            case RS_RESUME: {
                static const char *const names[] = { "Carrier", "Time",
                                                     "Stop" };
                uint8_t v = last_state.settings.scanResume;
                snprintf(name, sizeof(name), "On signal");
                snprintf(value, sizeof(value), "%s",
                         names[(v < SCAN_RESUME_NUM) ? v : 0]);
                break;
            }
            case RS_FOUND:
                snprintf(name, sizeof(name), "Found");
                snprintf(value, sizeof(value), "%u",
                         (unsigned)ui_state->found.n);
                break;
            default:
                snprintf(name, sizeof(name), "%s",
                         !r->copy  ? "Scan all" :
                         r->sweeps ? "Search all" : "Read anywhere");
                if (r->allMs != 0)
                    _ui_timeText(value, sizeof(value), r->allMs / 1000 + 1);
                break;
        }
        bool choice = (row == RS_STEP) || (row > RS_ALL);
        if (row == r->typing && row != RS_START) {
            if (!choice)
                typed = r->digits;
            else {
                /* An outline, the value as it is */
                point_t box = { 0, (uint16_t)(pos.y - rowH + 3) };
                small_selected(box, rowH, color_white, false);
            }
        }
        _ui_drawFreqRow(pos, rowH, name, value,
                        row == r->row && !(choice && r->typing == row),
                        typed);
        pos.y += rowH;
    }

    if (!r->copy) {
        /* Where the window is: there are rows above or below it */
        static const color_t track = { 48, 48, 48, 255 };
        const uint16_t h = 6 * 13;
        point_t bar = { CONFIG_SCREEN_WIDTH - 2, (uint16_t)(pos.y - rowH + 3
                                                            - h) };
        gfx_drawRect(bar, 2, h, track, true);
        bar.y = (uint16_t)(bar.y + h * first / RS_ROWS);
        gfx_drawRect(bar, 2, (uint16_t)(h * 6 / RS_ROWS), muted, true);
    }

    /* Under them, or why it cannot start or did not take what was typed */
    const char *no = (r->typing != 0)       ? NULL :
                     (r->refused != NULL)   ? r->refused :
                     (r->row < RS_ALL)      ? r->wrong :
                                              NULL;
    char help[48];
    if (no != NULL)
        snprintf(help, sizeof(help), "%s", no);
    else
        _ui_rangeHelp(r, help, sizeof(help));
    pos.x = layout.horizontal_pad;
    pos.y -= 2;
    gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, (no != NULL) ? warn : muted,
              "%s", help);
#ifdef CONFIG_UI_STATUS_BAR
    if (r->typing != 0)
        _ui_drawFooter("Set", (r->typing == RS_FROM || r->typing == RS_TO) ?
                                  "Cancel" : NULL);
    else
        _ui_drawFooter((r->row == RS_START || r->row == RS_ALL
                        || r->row == RS_CHANNELS)               ? "Start" :
                       (r->row == RS_FOUND)                     ? "Open" :
                                                                  "Change",
                       "Back");
#endif
}
#endif

/** How long ago, in one unit: "12s", "5m", "3h" */
static void _ui_foundAgo(char *buf, size_t len, long long ms)
{
    long s = (ms > 0) ? (long)(ms / 1000) : 0;
    if (s < 60)
        snprintf(buf, len, "%lds", s);
    else if (s < 3600)
        snprintf(buf, len, "%ldm", s / 60);
    else
        snprintf(buf, len, "%ldh", s / 3600);
}

#ifdef CONFIG_UI_TALL
/** The frequencies a VFO scan stopped on, newest first: green tunes one */
void _ui_drawScanFound(ui_state_t *ui_state)
{
    const struct scanFound *f = &ui_state->found;
    const long long now = getTick();
    int y = TALL_LIST_Y;

    gfx_clearScreen();
    tall_title(color_white, "Found");
    if (f->n == 0) {
        gfxFull_text(TALL_LEFT, 60, FULL_10PT, TEXT_ALIGN_LEFT, tallMuted,
                     "Nothing found yet");
        tall_wrap(86, FULL_8PT, 18, tallMuted,
                  "Where a scan stops is kept here until power off");
        tall_footer(NULL, "Back");
        return;
    }
    const uint8_t sel = (ui_state->menu_selected < f->n)
                            ? ui_state->menu_selected : (uint8_t)(f->n - 1);
    for (unsigned i = _ui_listFirst(sel, TALL_ROWS(y), f->n);
         i < f->n && y + TALL_ROW_H <= TALL_FOOT_Y; i++, y += TALL_ROW_H) {
        const struct scanFoundEntry *e = &f->e[i];
        char mhz[16], ago[12], line[SCAN_FOUND_WHO + 20];
        _ui_fullMhz(mhz, sizeof(mhz), e->hz);
        _ui_foundAgo(ago, sizeof(ago), now - e->when);
        if (e->who[0] != '\0')
            snprintf(line, sizeof(line), "%s ago, %s", ago, e->who);
        else
            snprintf(line, sizeof(line), "%s ago, %u time%s", ago,
                     (unsigned)e->times, (e->times == 1) ? "" : "s");
        const struct tallRow row = {
            .left = mhz, .leftColour = color_white,
            .right = _ui_modeShort(e->mode), .rightColour = tallMuted,
            .sub = line, .subColour = tallMuted,
        };
        tall_row(y, i == sel, &row);
    }
    tall_footer("Tune", "Back");
}
#else
/**
 * VFO scan > Found: the frequencies the scan stopped on, newest first, two
 * lines each: the frequency and mode; the last call there, how long ago
 * (keys: ui.c _ui_scanFoundKey()).
 */
void _ui_drawScanFound(ui_state_t *ui_state)
{
    static const color_t muted = { 150, 150, 150, 255 };
    static const color_t selBg = { 70, 70, 70, 255 };
    const struct scanFound *f = &ui_state->found;
    const uint8_t shown = 3;
    const uint16_t rowH = 25;
    uint16_t pad = layout.horizontal_pad;
    uint16_t width = CONFIG_SCREEN_WIDTH - 2 * pad;
    long long now = getTick();

    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color_white,
              "Found");
    if (f->n == 0) {
        point_t p = { pad, (uint16_t)(layout.line1_pos.y + 2) };
        gfx_print(p, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, muted,
                  "Nothing found yet");
        p.y += 16;
        gfx_print(p, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, muted,
                  "Where a VFO scan stops");
        p.y += 10;
        gfx_print(p, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, muted,
                  "stays until power off");
    }

    uint8_t sel = ui_state->menu_selected;
    if (f->n > 0 && sel >= f->n)
        sel = (uint8_t)(f->n - 1);
    uint8_t first = (sel >= shown) ? (uint8_t)(sel - shown + 1) : 0;
    uint16_t y = (uint16_t)(layout.line1_pos.y - 10);
    for (uint8_t i = first; i < f->n && i < first + shown; i++) {
        const struct scanFoundEntry *e = &f->e[i];
        char mhz[16], ago[12], who[SCAN_FOUND_WHO];

        if (i == sel) {
            point_t box = { pad, y };
            gfx_drawRect(box, width, rowH - 1, selBg, true);
        }
        point_t t = { (uint16_t)(pad + 2), (uint16_t)(y + 10) };
        _ui_fullMhz(mhz, sizeof(mhz), e->hz);
        gfx_print(t, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, color_white, "%s", mhz);
        gfx_print(t, FONT_SIZE_8PT, TEXT_ALIGN_RIGHT, color_white, "%s",
                  _ui_modeShort(e->mode));
        point_t u = { (uint16_t)(pad + 2), (uint16_t)(y + 21) };
        _ui_foundAgo(ago, sizeof(ago), now - e->when);
        if (e->who[0] != '\0')
            snprintf(who, sizeof(who), "%s", e->who);
        else
            snprintf(who, sizeof(who), "%u time%s", (unsigned)e->times,
                     (e->times == 1) ? "" : "s");
        /* What does not fit beside the time is cut: who talks first, whole,
         * as part of an ID would look like another one */
        char *from = strstr(who, " from ");
        if (from != NULL
            && _ui_menuTextWidth(FONT_SIZE_6PT, who) + 6
                       + _ui_menuTextWidth(FONT_SIZE_6PT, ago)
                   > width - 4)
            *from = '\0';
        while (who[0] != '\0'
               && _ui_menuTextWidth(FONT_SIZE_6PT, who) + 6
                          + _ui_menuTextWidth(FONT_SIZE_6PT, ago)
                      > width - 4)
            who[strlen(who) - 1] = '\0';
        gfx_print(u, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, muted, "%s", who);
        gfx_print(u, FONT_SIZE_6PT, TEXT_ALIGN_RIGHT, muted, "%s", ago);
        y = (uint16_t)(y + rowH);
    }
#ifdef CONFIG_UI_STATUS_BAR
    _ui_drawFooter((f->n > 0) ? "Tune" : NULL, "Back");
#endif
}
#endif
#endif

#ifdef CONFIG_TETRA
/*
 * The TETRA finder: the two hunts (with how far the one running has got),
 * their settings, then the networks the last hunt found
 */
static struct tetraStatus finderStatus UI_SCRATCH(finder);

/** Networks among the cells a hunt found */
static unsigned _ui_huntNetworks(const struct tetraStatus *ts)
{
    unsigned n = 0;
    for (unsigned i = 0; i < ts->nNets; i++) {
        bool seen = false;
        for (unsigned j = 0; j < i; j++)
            seen = seen || (ts->net[j].mcc == ts->net[i].mcc
                            && ts->net[j].mnc == ts->net[i].mnc);
        if (!seen)
            n++;
    }
    return n;
}

/** A cell found: "LA 28" of the one network, else "2013 LA28" */
static void _ui_huntCellName(char *buf, size_t len,
                             const struct tetraStatus *ts, unsigned i)
{
    const struct tetraStatusNet *n = &ts->net[i];
    if (n->la == 0)
        snprintf(buf, len, "%u-%u", (unsigned)n->mcc, (unsigned)n->mnc);
    else if (_ui_huntNetworks(ts) <= 1)
        snprintf(buf, len, "LA %u", (unsigned)n->la);
    else
        snprintf(buf, len, "%u LA%u", (unsigned)n->mnc, (unsigned)n->la);
}

/* The finder's spans, as tetraHuntSpan */
static const char *const finderSpans[] = { "+-5 MHz", "+-2 MHz",
                                           "+-10 MHz" };

static const char *_ui_finderSpan(void)
{
    uint8_t v = last_state.settings.tetraHuntSpan;
    return finderSpans[v < 3 ? v : 0];
}

static int _ui_getFinderEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    const struct tetraStatus *ts = &finderStatus;
    bool hunting = ts->searching && ts->huntPercent <= 100;
    switch (index) {
        case TF_NEARBY:
            sniprintf(buf, max_len, "%s", (hunting && !ts->huntAny)
                                          ? "Finding cell"
                                          : "Find nearby cell");
            return 0;
        case TF_RANGE:
            sniprintf(buf, max_len, "%s", (hunting && ts->huntRange)
                                          ? "Scanning range" : "Scan range");
            return 0;
        case TF_FROM:
            sniprintf(buf, max_len, "  From");
            return 0;
        case TF_TO:
            sniprintf(buf, max_len, "  To");
            return 0;
        case TF_ALL:
            sniprintf(buf, max_len, "%s",
                      (hunting && ts->huntAny && !ts->huntRange)
                          ? "Scanning bands" : "Scan all bands");
            return 0;
        case TF_HISTORY:
            sniprintf(buf, max_len, "History");
            return 0;
        case TF_AUTO:
            sniprintf(buf, max_len, "Auto find");
            return 0;
        default:
            return -1;
    }
}

/** What a hunt of a width takes: "6 s-2.3 min", "1.8-4.0 min" */
static void _ui_huntTakes(char *buf, size_t len, uint32_t width)
{
    unsigned least, most;
    char a[24], b[24];
    tetraHunt_estimate(width, &least, &most);
    _ui_timeText(a, sizeof(a), least);
    _ui_timeText(b, sizeof(b), most);
    /* The unit once, when it is the same */
    char *unit = strchr(a, ' ');
    if (unit != NULL && strstr(b, unit) != NULL)
        *unit = '\0';
    snprintf(buf, len, "%s-%s", a, b);
}

/**
 * The finder's line for the range: what it hunts and how long that takes.
 *
 * @return false if it can't be hunted.
 */
static bool _ui_finderRange(char *buf, size_t len, bool limits)
{
    static const uint32_t spans[] = { TETRA_HUNT_SPAN_5, TETRA_HUNT_SPAN_2,
                                      TETRA_HUNT_SPAN_10 };
    uint8_t v = last_state.settings.tetraHuntSpan;
    uint32_t span = spans[v < 3 ? v : 0];
    uint32_t from = last_state.settings.tetraHuntLo;
    uint32_t to = last_state.settings.tetraHuntHi;
    uint32_t lo, hi;
    char takes[28];

    /* Not set: around the frequency T mode is on */
    if (from == 0 && to == 0) {
        snprintf(buf, len, "Any network, %s", _ui_finderSpan());
        return true;
    }
    if (!tetraHunt_range(from, to, 0, span, &lo, &hi)) {
        snprintf(buf, len, "Too narrow, min 0.1 MHz");
        return false;
    }
    if (limits) {
        char a[12], b[12];
        _ui_shortMhz(a, sizeof(a), lo);
        _ui_shortMhz(b, sizeof(b), hi);
        snprintf(buf, len, "Scans %s-%s", a, b);
        return true;
    }
    _ui_huntTakes(takes, sizeof(takes), hi - lo);
    snprintf(buf, len, "Any network, %s", takes);
    return true;
}

static int _ui_getFinderValueName(char *buf, uint8_t max_len, uint8_t index)
{
    const struct tetraStatus *ts = &finderStatus;
    bool hunting = ts->searching && ts->huntPercent <= 100;
    switch (index) {
        case TF_NEARBY:
        case TF_RANGE:
        case TF_ALL:
            if (hunting && ts->huntAny == (index != TF_NEARBY)
                && ts->huntRange == (index == TF_RANGE))
                sniprintf(buf, max_len, "%u%%", (unsigned)ts->huntPercent);
            else
                buf[0] = '\0';
            return 0;
        case TF_HISTORY: {
            struct tetraHuntSeen seen[TETRA_HUNT_HISTORY];
            unsigned n = tetraStatus_history(seen);
            if (n != 0)
                sniprintf(buf, max_len, "%u", n);
            else
                buf[0] = '\0';
            return 0;
        }
        case TF_FROM:
        case TF_TO: {
            uint32_t hz = (index == TF_FROM) ? last_state.settings.tetraHuntLo
                                             : last_state.settings.tetraHuntHi;
            if (hz == 0)
                sniprintf(buf, max_len, "Auto");
            else
                _ui_fullMhz(buf, max_len, hz);
            return 0;
        }
        case TF_AUTO:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.tetraHuntOff ? currentLanguage->off
                                                       : currentLanguage->on);
            return 0;
        default:
            return -1;
    }
}

/* The finder's rows on screen: the line under them says what the one
 * selected does */
#define FINDER_ROWS_SHOWN 5

/** The finder's rows, as _ui_drawMenuListValue() but for the frequencies
 * (their last digits small, one being typed in an outline) and the last
 * place, left for the line */
#ifdef CONFIG_UI_TALL
/* The finder being drawn: the limit typed */
static const ui_state_t *finderUi;

static int _ui_getFinderTallValue(char *buf, uint8_t max_len, uint8_t index)
{
    if (index == 0 || finderUi->tf_typing != index)
        return _ui_getFinderValueName(buf, max_len, index);
    const char *d = finderUi->tf_digits;
    if (strlen(d) > 3)
        snprintf(buf, max_len, "%.3s.%s_", d, d + 3);
    else
        snprintf(buf, max_len, "%s_", d);
    return 0;
}

static void _ui_drawFinderRows(const ui_state_t *ui_state, point_t *pos,
                               uint16_t rowH)
{
    char name[MAX_ENTRY_LEN] = "", value[MAX_ENTRY_LEN] = "";
    const uint8_t sel = ui_state->menu_selected;
    const bool typing = ui_state->tf_typing != 0;

    (void)pos;
    (void)rowH;
    finderUi = ui_state;
    tall_list(sel, _ui_getFinderEntryName, _ui_getFinderTallValue,
              typing && ui_state->tf_typing == sel);
    if (!typing) {
        _ui_getFinderEntryName(name, sizeof(name), sel);
        _ui_getFinderValueName(value, sizeof(value), sel);
        announceMenuItemIfNeeded(name, value, false);
    }
    tall_footer(typing ? "Set" : "Select", typing ? "Cancel" : "Back");
}
#else
static void _ui_drawFinderRows(const ui_state_t *ui_state, point_t *pos,
                               uint16_t rowH)
{
    uint8_t sel = ui_state->menu_selected;
    uint16_t first = _ui_listFirst(sel, FINDER_ROWS_SHOWN, TETRA_FINDER_ROWS);

    for (uint8_t i = 0; i < FINDER_ROWS_SHOWN; i++) {
        uint8_t row = (uint8_t)(first + i);
        char name[MAX_ENTRY_LEN] = "", value[MAX_ENTRY_LEN] = "";
        bool typing = (row == sel) && (ui_state->tf_typing == row)
                   && (row != 0);

        _ui_getFinderEntryName(name, sizeof(name), row);
        _ui_getFinderValueName(value, sizeof(value), row);
        _ui_drawFreqRow(*pos, rowH, name, value, row == sel,
                        typing ? ui_state->tf_digits : NULL);
        pos->y += rowH;
    }
#ifdef CONFIG_UI_STATUS_BAR
    if (ui_state->tf_typing != 0)
        _ui_drawFooter("Set", "Cancel");
    else
        _ui_drawFooter("Select", "Back");
#endif
}
#endif

void _ui_drawTetraFinder(ui_state_t* ui_state)
{
    static const color_t muted = { 150, 150, 150, 255 };
    static const color_t warn = { 255, 191, 0, 255 };
    char help[48];
    bool ok = true;

    tetra_getStatus(&finderStatus);
    if (ui_state->menu_selected >= TETRA_FINDER_ROWS)
        ui_state->menu_selected = TETRA_FINDER_ROWS - 1;
    gfx_clearScreen();
    _ui_title(color_white, "TETRA finder");
    point_t pos;
    uint16_t rowH;
    uint8_t fit;
    _ui_listRows(&pos, &rowH, &fit);
    _ui_drawFinderRows(ui_state, &pos, rowH);

    /* Under the rows: what the one selected does */
    switch (ui_state->menu_selected) {
        case TF_NEARBY:
            snprintf(help, sizeof(help), "This network, %s",
                     _ui_finderSpan());
            break;
        case TF_RANGE:
            ok = _ui_finderRange(help, sizeof(help), false);
            break;
        case TF_FROM:
        case TF_TO:
            if (ui_state->tf_typing != 0 || (last_state.settings.tetraHuntLo == 0
                && last_state.settings.tetraHuntHi == 0))
                snprintf(help, sizeof(help), "Type MHz, 0: Auto");
            else
                ok = _ui_finderRange(help, sizeof(help), true);
            break;
        case TF_ALL: {
            char takes[28];
            _ui_huntTakes(takes, sizeof(takes), TETRA_HUNT_BANDS_HZ);
            snprintf(help, sizeof(help), "Any network, %s", takes);
            break;
        }
        case TF_HISTORY:
            snprintf(help, sizeof(help), "Cells found before");
            break;
        default:
            snprintf(help, sizeof(help), "No cell 15 s: finds nearby");
            break;
    }
    /* The hunts need T mode, which can be turned off (Settings > General) */
    if (settings_modeOff(&last_state.settings, OPMODE_TETRA)
        && (ui_state->menu_selected == TF_NEARBY
            || ui_state->menu_selected == TF_RANGE
            || ui_state->menu_selected == TF_ALL)) {
        snprintf(help, sizeof(help), "TETRA mode is off");
        ok = false;
    }
    /* Why a hunt did not start, or a limit was not taken */
    if (ui_state->tf_status != NULL && ui_state->tf_typing == 0) {
        snprintf(help, sizeof(help), "%s", ui_state->tf_status);
        ok = false;
    }
#ifdef CONFIG_UI_TALL
    (void)fit;
    tall_rule(236);
    tall_wrap(256, FULL_8PT, 18, ok ? muted : warn, help);
    return;
#endif
    if (fit <= FINDER_ROWS_SHOWN)
        return;
    pos.x = layout.horizontal_pad;
    pos.y -= 2;
    gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, ok ? muted : warn, "%s",
              help);
}

/*
 * A hunt running: what it does (sweeping, checking the peaks, trying one),
 * the frequency, the span and a bar. Ended: what it found.
 */
#ifdef CONFIG_UI_TALL
void _ui_drawTetraHunt(ui_state_t* ui_state)
{
    static const color_t bad = { 240, 60, 50, 255 };
    struct tetraStatus ts;
    char t[48], mhz[16], mhz2[16];

    tetra_getStatus(&ts);
    const struct tetraStatusHunt *h = &ts.hunt;

    gfx_clearScreen();
    tall_title(color_white, ts.huntRange ? "Scan range"
                            : ts.huntAny ? "Scan all bands"
                                         : "Find nearby cell");

    if (ts.searching && ts.huntPercent <= 100) {
        const char *what = "Starting";
        if (h->phase == TETRA_HUNT_SWEEP) {
            what = "Sweeping";
        } else if (h->phase == TETRA_HUNT_REFINE) {
            what = "Checking peaks";
        } else if (h->phase == TETRA_HUNT_TRY) {
            snprintf(t, sizeof(t), "Trying %u of %u",
                     (unsigned)h->tryIndex + 1, (unsigned)h->tries);
            what = t;
        }
        gfxFull_text(TALL_LEFT, 62, FULL_10PT, TEXT_ALIGN_LEFT, yellow_fab413,
                     what);
        if (h->hz != 0)
            tall_freq(6, 111, FULL_24PT, h->hz, color_white);
        if (h->hi > h->lo) {
            _ui_shortMhz(mhz, sizeof(mhz), h->lo);
            _ui_shortMhz(mhz2, sizeof(mhz2), h->hi);
            snprintf(t, sizeof(t), "%s to %s MHz", mhz, mhz2);
            gfxFull_text(TALL_LEFT, 142, FULL_8PT, TEXT_ALIGN_LEFT, tallMuted,
                         t);
        }
        snprintf(t, sizeof(t), "%u%%", (unsigned)ts.huntPercent);
        gfxFull_text(TALL_RIGHT, 142, FULL_8PT, TEXT_ALIGN_RIGHT, color_white,
                     t);
        tall_progress(152, ts.huntPercent, yellow_fab413);
        if (ts.huntAny && ts.nNets != 0) {
            snprintf(t, sizeof(t), "%u cell%s so far", (unsigned)ts.nNets,
                     ts.nNets == 1 ? "" : "s");
            gfxFull_text(TALL_LEFT, 190, FULL_9PT, TEXT_ALIGN_LEFT, tallGreen,
                         t);
        }
        tall_footer(NULL, "Stop");
        return;
    }

    const char *what = "Starting";
    color_t colour = yellow_fab413;
    const unsigned nets = _ui_huntNetworks(&ts);
    if (h->result == TETRA_STATUS_HUNT_CELL
        || h->result == TETRA_STATUS_HUNT_NETS) {
        if (nets == 1)
            snprintf(t, sizeof(t), "Found %u-%u", (unsigned)ts.net[0].mcc,
                     (unsigned)ts.net[0].mnc);
        else if (nets > 1)
            snprintf(t, sizeof(t), "%u networks", nets);
        else
            snprintf(t, sizeof(t), "Found a cell");
        what = t;
        colour = tallGreen;
    } else if (h->result == TETRA_STATUS_HUNT_NOTHING) {
        what = "Nothing found";
        colour = bad;
    } else if (h->result == TETRA_STATUS_HUNT_STOPPED) {
        what = "Stopped";
        colour = tallMuted;
    }
    gfxFull_text(TALL_LEFT, 58, FULL_12PT, TEXT_ALIGN_LEFT, colour, what);
    if (h->result == TETRA_STATUS_HUNT_NONE) {
        tall_footer(NULL, "Back");
        return;
    }

    /* The country of the network; back where, if nothing was found */
    const char *country = (nets == 1) ? tetraHunt_country(ts.net[0].mcc)
                                      : NULL;
    t[0] = '\0';
    if (country != NULL) {
        snprintf(t, sizeof(t), "%s", country);
    } else if (ts.nNets == 0 && h->resultHz != 0) {
        _ui_fullMhz(mhz, sizeof(mhz), h->resultHz);
        snprintf(t, sizeof(t), "Back on %s", mhz);
    }
    gfxFull_text(TALL_LEFT, 80, FULL_8PT, TEXT_ALIGN_LEFT, tallMuted, t);

    /* The cells found, then Hunt again: green tunes the one picked */
    const uint8_t rows = (uint8_t)(ts.nNets + 1);
    if (ui_state->menu_selected >= rows)
        ui_state->menu_selected = rows - 1;
    const uint8_t sel = ui_state->menu_selected;
    int y = 90;
    for (unsigned r = _ui_listFirst(sel, TALL_ROWS(y), rows);
         r < rows && y + TALL_ROW_H <= TALL_FOOT_Y; r++, y += TALL_ROW_H) {
        struct tallRow row = {
            .left = "Hunt again", .leftColour = color_white,
            .sub = "", .subColour = tallMuted,
        };
        char name[24], level[12];
        if (r < ts.nNets) {
            _ui_huntCellName(name, sizeof(name), &ts, r);
            _ui_fullMhz(mhz, sizeof(mhz), ts.net[r].freq);
            snprintf(level, sizeof(level), "%d dBm", (int)ts.net[r].rssi);
            row.left = mhz;
            row.sub = name;
            row.right = level;
            row.rightColour = tallMuted;
        } else {
            row.sub = "Start over";
        }
        tall_row(y, r == sel, &row);
    }
    tall_footer(sel < ts.nNets ? "Tune" : "Hunt", "Back");
}
#else
void _ui_drawTetraHunt(ui_state_t* ui_state)
{
    static const color_t muted = { 150, 150, 150, 255 };
    static const color_t busy = { 255, 191, 0, 255 };
    static const color_t good = { 60, 230, 90, 255 };
    static const color_t bad = { 240, 60, 50, 255 };
    struct tetraStatus ts;
    char text[40], mhz[16], mhz2[16];

    tetra_getStatus(&ts);
    const struct tetraStatusHunt *h = &ts.hunt;
    bool running = ts.searching && ts.huntPercent <= 100;
    uint16_t pad = layout.horizontal_pad;
    uint16_t width = CONFIG_SCREEN_WIDTH - 2 * pad;
    point_t p = { pad, (uint16_t)(layout.line1_pos.y + 2) };
    point_t hint = { pad, (uint16_t)(CONFIG_SCREEN_HEIGHT - 3) };

    gfx_clearScreen();
    _ui_title(color_white, ts.huntRange ? "Scan range"
                         : ts.huntAny ? "Scan all bands" : "Find nearby cell");

    if (running) {
        const char *what = "Starting";
        switch (h->phase) {
            case TETRA_HUNT_SWEEP:
                what = "Sweeping";
                break;
            case TETRA_HUNT_REFINE:
                what = "Checking peaks";
                break;
            case TETRA_HUNT_TRY:
                snprintf(text, sizeof(text), "Trying %u of %u",
                         (unsigned)h->tryIndex + 1, (unsigned)h->tries);
                what = text;
                break;
            default:
                break;
        }
        gfx_print(p, FONT_SIZE_10PT, TEXT_ALIGN_LEFT, busy, "%s", what);
        p.y += 20;
        if (h->hz != 0) {
            _ui_fullMhz(mhz, sizeof(mhz), h->hz);
            gfx_print(p, FONT_SIZE_10PT, TEXT_ALIGN_LEFT, color_white,
                      "%s", mhz);
        }
        p.y += 15;
        if (h->hi > h->lo) {
            _ui_shortMhz(mhz, sizeof(mhz), h->lo);
            _ui_shortMhz(mhz2, sizeof(mhz2), h->hi);
            gfx_print(p, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, muted,
                      "%s-%s MHz", mhz, mhz2);
        }
        /* The percent at the end of that line, then the bar */
        gfx_print(p, FONT_SIZE_6PT, TEXT_ALIGN_RIGHT, color_white, "%u%%",
                  (unsigned)ts.huntPercent);
        p.y += 4;
        gfx_drawRect(p, width, 7, muted, false);
        uint16_t fill = (uint16_t)((width - 2) * ts.huntPercent / 100);
        if (fill != 0) {
            point_t f = { (uint16_t)(p.x + 1), (uint16_t)(p.y + 1) };
            gfx_drawRect(f, fill, 5, busy, true);
        }
        if (ts.huntAny && ts.nNets != 0) {
            p.y += 17;
            gfx_print(p, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, good,
                      "%u cell%s so far", (unsigned)ts.nNets,
                      ts.nNets == 1 ? "" : "s");
        }
        gfx_print(hint, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, muted,
                  "OK or Back: stop");
        return;
    }

    const char *what = "Starting";
    color_t col = busy;
    switch (h->result) {
        case TETRA_STATUS_HUNT_CELL:
        case TETRA_STATUS_HUNT_NETS: {
            /* One network: its code; the rows are its cells */
            unsigned nets = _ui_huntNetworks(&ts);
            if (nets == 1)
                snprintf(text, sizeof(text), "%s%u-%u",
                         h->result == TETRA_STATUS_HUNT_CELL ? "Found " : "",
                         (unsigned)ts.net[0].mcc, (unsigned)ts.net[0].mnc);
            else if (nets > 1)
                snprintf(text, sizeof(text), "%u networks", nets);
            else
                snprintf(text, sizeof(text), "Found a cell");
            what = text;
            col = good;
            break;
        }
        case TETRA_STATUS_HUNT_NOTHING:
            what = "Nothing found";
            col = bad;
            break;
        case TETRA_STATUS_HUNT_STOPPED:
            what = "Stopped";
            col = muted;
            break;
        default:
            break;
    }
    gfx_print(p, FONT_SIZE_10PT, TEXT_ALIGN_LEFT, col, "%s", what);
    if (h->result == TETRA_STATUS_HUNT_NONE)
        return;

    /* Under it: the countries of the cells (stopped with one network: its
     * code first, the line above does not say it) */
    if (ts.nNets != 0) {
        char line[40] = "";
        size_t len = 0;
        unsigned named = 0;
        if (h->result == TETRA_STATUS_HUNT_STOPPED
            && _ui_huntNetworks(&ts) == 1)
            len = (size_t)snprintf(line, sizeof(line), "%u-%u",
                                   (unsigned)ts.net[0].mcc,
                                   (unsigned)ts.net[0].mnc);
        for (unsigned i = 0; i < ts.nNets; i++) {
            const char *c = tetraHunt_country(ts.net[i].mcc);
            bool seen = (c == NULL);
            for (unsigned j = 0; j < i && !seen; j++)
                seen = tetraHunt_country(ts.net[j].mcc) == c;
            if (seen)
                continue;
            char more[56];
            snprintf(more, sizeof(more), "%s%s%s", line,
                     named != 0 ? ", " : (len != 0 ? " " : ""), c);
            if (_ui_menuTextWidth(FONT_SIZE_6PT, more) > width)
                break;
            len = (size_t)snprintf(line, sizeof(line), "%s", more);
            named++;
        }
        if (len != 0) {
            p.y += 11;
            gfx_print(p, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, muted, "%s", line);
            p.y -= 3;
        }
    }

    /* The networks found, then Hunt again: green tunes the one picked */
    uint8_t rows = (uint8_t)(ts.nNets + 1);
    if (ui_state->menu_selected >= rows)
        ui_state->menu_selected = rows - 1;
    uint8_t sel = ui_state->menu_selected;
    const uint8_t shown = 4;
    uint8_t first = (sel >= shown) ? (uint8_t)(sel - shown + 1) : 0;
    static const color_t selBg = { 70, 70, 70, 255 };
    p.y += 8;
    for (uint8_t r = first; r < rows && r < first + shown; r++) {
        point_t box = { pad, p.y };
        p.y += 13;
        if (r == sel)
            gfx_drawRect(box, width, 13, selBg, true);
        point_t t = { (uint16_t)(pad + 2), (uint16_t)(p.y - 3) };
        if (r < ts.nNets) {
            const struct tetraStatusNet *n = &ts.net[r];
            char name[16];
            _ui_huntCellName(name, sizeof(name), &ts, r);
            _ui_fullMhz(mhz, sizeof(mhz), n->freq);
            gfx_print(t, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, color_white,
                      "%s  %s", name, mhz);
            point_t rt = { (uint16_t)(pad + 2), t.y };
            gfx_print(rt, FONT_SIZE_6PT, TEXT_ALIGN_RIGHT, muted, "%d",
                      (int)n->rssi);
        } else {
            gfx_print(t, FONT_SIZE_6PT, TEXT_ALIGN_LEFT,
                      ts.nNets ? muted : color_white, "Hunt again");
        }
    }
    if (ts.nNets == 0 && h->resultHz != 0) {
        _ui_fullMhz(mhz, sizeof(mhz), h->resultHz);
        p.y += 12;
        gfx_print(p, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, muted, "back on %s",
                  mhz);
    }
    gfx_print(hint, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, muted, "%s",
              sel < ts.nNets ? "OK: tune  Back: finder"
                             : "OK: hunt  Back: finder");
}
#endif

/** How long ago, short: "now", "40s", "12m", "3h", "2d" */
static void _ui_huntAgo(char *buf, size_t len, long long ms)
{
    long s = (long)(ms / 1000);
    if (s < 5)
        snprintf(buf, len, "now");
    else if (s < 60)
        snprintf(buf, len, "%lds", s);
    else if (s < 3600)
        snprintf(buf, len, "%ldm", s / 60);
    else if (s < 86400)
        snprintf(buf, len, "%ldh", s / 3600);
    else
        snprintf(buf, len, "%ldd", s / 86400);
}

/*
 * The finder's History: the cells the hunts found, newest first, two
 * lines each: the network and its country, how long ago; the location
 * area, frequency and level.
 */
#ifdef CONFIG_UI_TALL
void _ui_drawTetraHistory(ui_state_t* ui_state)
{
    struct tetraHuntSeen seen[TETRA_HUNT_HISTORY];
    struct tetraStatus ts;
    const unsigned n = tetraStatus_history(seen);
    const long long now = getTick();
    int y = TALL_LIST_Y;

    tetra_getStatus(&ts);
    const bool hunting = ts.searching && ts.huntPercent <= 100;
    gfx_clearScreen();
    tall_title(color_white, "Hunt history");
    tall_footer((n != 0 && !hunting) ? "Tune" : NULL, "Back");
    if (hunting)
        tall_footerCentre("Hunt running");
    if (n == 0) {
        tall_wrap(60, FULL_9PT, 20, tallMuted,
                  "Cells the hunts find come here, newest first");
        return;
    }
    if (ui_state->menu_selected >= n)
        ui_state->menu_selected = (uint8_t)(n - 1);
    const uint8_t sel = ui_state->menu_selected;
    for (unsigned r = _ui_listFirst(sel, TALL_ROWS(y), (uint16_t)n);
         r < n && y + TALL_ROW_H <= TALL_FOOT_Y; r++, y += TALL_ROW_H) {
        const struct tetraHuntSeen *e = &seen[r];
        const char *country = tetraHunt_country(e->mcc);
        char name[40], where[32], mhz[16], ago[16];
        snprintf(name, sizeof(name), "%u-%u%s%s", (unsigned)e->mcc,
                 (unsigned)e->mnc, country ? " " : "", country ? country : "");
        _ui_huntAgo(ago, sizeof(ago), now - e->when);
        _ui_fullMhz(mhz, sizeof(mhz), e->freq);
        if (e->la != 0)
            snprintf(where, sizeof(where), "LA %u  %s", (unsigned)e->la, mhz);
        else
            snprintf(where, sizeof(where), "%s", mhz);
        const struct tallRow row = {
            .left = name, .leftColour = color_white,
            .right = ago, .rightColour = tallMuted,
            .sub = where, .subColour = tallMuted,
        };
        tall_row(y, r == sel, &row);
    }
}
#else
void _ui_drawTetraHistory(ui_state_t* ui_state)
{
    static const color_t muted = { 150, 150, 150, 255 };
    static const color_t selBg = { 70, 70, 70, 255 };
    struct tetraHuntSeen seen[TETRA_HUNT_HISTORY];
    struct tetraStatus ts;
    char mhz[16], ago[16];

    unsigned n = tetraStatus_history(seen);
    tetra_getStatus(&ts);
    bool hunting = ts.searching && ts.huntPercent <= 100;
    long long now = getTick();
    uint16_t pad = layout.horizontal_pad;
    uint16_t width = CONFIG_SCREEN_WIDTH - 2 * pad;
    point_t hint = { pad, (uint16_t)(CONFIG_SCREEN_HEIGHT - 3) };

    gfx_clearScreen();
    _ui_title(color_white, "Hunt history");
    if (n == 0) {
        point_t p = { pad, (uint16_t)(layout.line1_pos.y + 2) };
        gfx_print(p, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, muted,
                  "Nothing found yet");
        p.y += 16;
        gfx_print(p, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, muted,
                  "Cells the hunts find");
        p.y += 10;
        gfx_print(p, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, muted,
                  "come here, newest first");
        gfx_print(hint, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, muted,
                  "Back: finder");
        return;
    }

    if (ui_state->menu_selected >= n)
        ui_state->menu_selected = (uint8_t)(n - 1);
    uint8_t sel = ui_state->menu_selected;
    const uint8_t shown = 3;
    const uint16_t rowH = 25;
    uint8_t first = (sel >= shown) ? (uint8_t)(sel - shown + 1) : 0;
    uint16_t y = (uint16_t)(layout.line1_pos.y - 10);
    for (uint8_t r = first; r < n && r < first + shown; r++) {
        const struct tetraHuntSeen *e = &seen[r];
        if (r == sel) {
            point_t box = { pad, y };
            gfx_drawRect(box, width, rowH - 1, selBg, true);
        }
        const char *country = tetraHunt_country(e->mcc);
        point_t t = { (uint16_t)(pad + 2), (uint16_t)(y + 10) };
        gfx_print(t, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, color_white,
                  "%u-%u%s%s", (unsigned)e->mcc, (unsigned)e->mnc,
                  country ? " " : "", country ? country : "");
        /* The place and frequency; how long ago on the right */
        _ui_huntAgo(ago, sizeof(ago), now - e->when);
        _ui_fullMhz(mhz, sizeof(mhz), e->freq);
        char where[32];
        if (e->la != 0)
            snprintf(where, sizeof(where), "LA %u  %s", (unsigned)e->la, mhz);
        else
            snprintf(where, sizeof(where), "%s", mhz);
        if (_ui_menuTextWidth(FONT_SIZE_6PT, where) + 6
            + _ui_menuTextWidth(FONT_SIZE_6PT, ago) > width - 4)
            snprintf(where, sizeof(where), "%s", mhz);
        point_t rt = { (uint16_t)(pad + 2), (uint16_t)(y + 21) };
        gfx_print(rt, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, muted, "%s", where);
        gfx_print(rt, FONT_SIZE_6PT, TEXT_ALIGN_RIGHT, muted, "%s", ago);
        y = (uint16_t)(y + rowH);
    }
    gfx_print(hint, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, muted, "%s",
              hunting ? "Hunt running  Back: finder"
                      : "OK: tune  Back: finder");
}
#endif

void _ui_drawSettingsTetra(ui_state_t* ui_state)
{
    gfx_clearScreen();
    _ui_title(color_white, "TETRA");
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_getTetraEntryName, _ui_getTetraValueName);
}
#endif

#ifdef CONFIG_DMR_RX
void _ui_drawSettingsDmr(ui_state_t* ui_state)
{
    gfx_clearScreen();
    _ui_title(color_white, "DMR");
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_getDmrEntryName, _ui_getDmrValueName);
}
#endif

#ifdef CONFIG_NXDN_RX
extern const char *const settings_nxdn_items[];

static int _ui_getNxdnEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_nxdn_num) return -1;
    sniprintf(buf, max_len, "%s", settings_nxdn_items[index]);
    return 0;
}

static int _ui_getNxdnValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_nxdn_num) return -1;
    switch(index)
    {
        case NXDN_RATE:
            sniprintf(buf, max_len, "%s",
                      last_state.nxdn96 ? "NXDN96" : "NXDN48");
            break;
        case NXDN_RAN:
            if(last_state.settings.nxdnRan == 0)
                sniprintf(buf, max_len, "Any");
            else
                sniprintf(buf, max_len, "%u", last_state.settings.nxdnRan - 1);
            break;
        case NXDN_FOLLOW:
            sniprintf(buf, max_len, "%s", last_state.settings.nxdnNoFollow ?
                          currentLanguage->off : currentLanguage->on);
            break;
        case NXDN_ENCRYPTED:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.nxdnHideEnc ? "Hide" : "Show");
            break;
#ifdef CONFIG_NXDN_TX
        case NXDN_TX_RAN:
            sniprintf(buf, max_len, "%u",
                      nxdnTx_ran(last_state.settings.nxdnTxRan));
            break;
        case NXDN_TX_TG:
            sniprintf(buf, max_len, "%u",
                      nxdnTx_talkgroup(last_state.settings.nxdnTxTg));
            break;
        case NXDN_TX_ID:
            sniprintf(buf, max_len, "%u",
                      nxdnTx_unitId(last_state.settings.nxdnTxId));
            break;
        case NXDN_POWER: {
            uint32_t p = last_state.channel.power;
            if (p % 1000 == 0)
                sniprintf(buf, max_len, "%lu W", (unsigned long)(p / 1000));
            else
                sniprintf(buf, max_len, "%lu.%lu W", (unsigned long)(p / 1000),
                          (unsigned long)(p % 1000 / 100));
            break;
        }
#endif
#ifdef CONFIG_TETRA_CALLREC
        case NXDN_SAVE_CALLS:
            sniprintf(buf, max_len, "%s",
                      (last_state.settings.saveModes & (1u << OPMODE_NXDN)) ?
                          currentLanguage->on : currentLanguage->off);
            break;
#endif
    }
    return 0;
}

void _ui_drawSettingsNxdn(ui_state_t* ui_state)
{
    gfx_clearScreen();
    _ui_title(color_white, "NXDN");
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_getNxdnEntryName, _ui_getNxdnValueName);
}
#endif

#ifdef CONFIG_DPMR
extern const char *const settings_dpmr_items[];

static int _ui_getDpmrEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_dpmr_num) return -1;
    sniprintf(buf, max_len, "%s", settings_dpmr_items[index]);
    return 0;
}

static int _ui_getDpmrValueName(char *buf, uint8_t max_len, uint8_t index)
{
    switch(index)
    {
        case DPMR_CODE:
            if(last_state.settings.dpmrCode == 0)
                sniprintf(buf, max_len, "Any");
            else
                sniprintf(buf, max_len, "%u", last_state.settings.dpmrCode - 1);
            break;
#ifdef CONFIG_DPMR_TX
        case DPMR_TX_CODE: {
            // Auto: the one the standard gives the frequency
            uint8_t code = dpmrTx_code(last_state.settings.dpmrTxCode,
                last_state.channel.tx_frequency,
                dpmrTx_called(last_state.settings.dpmrTxTo));
            sniprintf(buf, max_len, (last_state.settings.dpmrTxCode == 0) ?
                          "Auto (%u)" : "%u", code);
            break;
        }
        case DPMR_TX_TO:
        case DPMR_TX_ID: {
            char id[DPMR_ID_TEXT];
            dpmr_idText((index == DPMR_TX_TO) ?
                            dpmrTx_called(last_state.settings.dpmrTxTo) :
                            dpmrTx_own(last_state.settings.dpmrTxId), id);
            sniprintf(buf, max_len, "%s", id);
            break;
        }
        case DPMR_POWER: {
            uint32_t p = last_state.channel.power;
            if (p % 1000 == 0)
                sniprintf(buf, max_len, "%lu W", (unsigned long)(p / 1000));
            else
                sniprintf(buf, max_len, "%lu.%lu W", (unsigned long)(p / 1000),
                          (unsigned long)(p % 1000 / 100));
            break;
        }
#endif
        default:
            return -1;
    }
    return 0;
}

void _ui_drawSettingsDpmr(ui_state_t* ui_state)
{
    gfx_clearScreen();
    _ui_title(color_white, "dPMR");
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_getDpmrEntryName, _ui_getDpmrValueName);
}
#endif

#ifdef CONFIG_P25_RX
extern const char *const settings_p25_items[];

static int _ui_getP25EntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_p25_num) return -1;
    sniprintf(buf, max_len, "%s", settings_p25_items[index]);
    return 0;
}

static int _ui_getP25ValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_p25_num) return -1;
    switch(index)
    {
        case P25_FOLLOW:
            sniprintf(buf, max_len, "%s", last_state.settings.p25NoFollow ?
                          currentLanguage->off : currentLanguage->on);
            break;
        case P25_ENCRYPTED:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.p25HideEnc ? "Hide" : "Show");
            break;
        case P25_LISTED:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.p25Listed ? "Listed" : "All");
            break;
#ifdef CONFIG_P25_TX
        case P25_TX_TG:
            sniprintf(buf, max_len, "%u",
                      p25Tx_talkgroup(last_state.settings.p25TxTg));
            break;
        case P25_TX_ID:
            sniprintf(buf, max_len, "%lu", (unsigned long)
                      p25Tx_radioId(last_state.settings.p25TxId));
            break;
        case P25_POWER: {
            uint32_t p = last_state.channel.power;
            if (p % 1000 == 0)
                sniprintf(buf, max_len, "%lu W", (unsigned long)(p / 1000));
            else
                sniprintf(buf, max_len, "%lu.%lu W", (unsigned long)(p / 1000),
                          (unsigned long)(p % 1000 / 100));
            break;
        }
#endif
#ifdef CONFIG_TETRA_CALLREC
        case P25_SAVE_CALLS:
            sniprintf(buf, max_len, "%s",
                      (last_state.settings.saveModes & (1u << OPMODE_P25)) ?
                          currentLanguage->on : currentLanguage->off);
            break;
#endif
    }
    return 0;
}

void _ui_drawSettingsP25(ui_state_t* ui_state)
{
    gfx_clearScreen();
    _ui_title(color_white, "P25");
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_getP25EntryName, _ui_getP25ValueName);
}
#endif

#ifdef CONFIG_EXTRA_RAM
/** Settings > Extra memory (_ui_extraRamKey() in ui.c) */
void _ui_drawExtraRam(ui_state_t *ui_state)
{
    const bool on = platform_extraRam();
    const enum extraRamBlock block = platform_extraRamBlock();
    const char *text;

    gfx_clearScreen();
    if (ui_state->edit_mode) {
        tall_title(color_white, on ? "Turn it off?" : "Turn it on?");
        tall_wrap(60, FULL_9PT, 20, color_white,
                  on ? "Back to how the radio was made. The radio restarts."
                     : "This changes a setting in the processor itself, "
                       "which other firmware sees too. Don't switch off "
                       "meanwhile. The radio restarts. You can turn it off "
                       "here again.");
        gfxFull_text(TALL_LEFT, 226, FULL_9PT, TEXT_ALIGN_LEFT, tallMuted,
                     "Type " EXTRA_RAM_CODE " to go on");
        gfxFull_text(TALL_LEFT, 262, FULL_18PT, TEXT_ALIGN_LEFT, color_white,
                     ui_state->extra_digits[0] ? ui_state->extra_digits : "_");
        tall_footer(NULL, "Back");
        return;
    }
    tall_title(color_white, "Extra memory");
    gfxFull_text(TALL_LEFT, 70, FULL_18PT, TEXT_ALIGN_LEFT, color_white,
                 on ? "On" : "Off");
    if (on)
        text = "NXDN, P25, D-STAR, YSF, dPMR and DMR speech are there. Some "
               "of the rest runs a little slower.";
    else
        text = "Needed for NXDN, P25, D-STAR, YSF, dPMR and DMR speech. "
               "Everything else works without.";
    tall_wrap(100, FULL_9PT, 20, tallMuted, text);
    if (ui_state->extra_failed)
        text = "The processor refused. Nothing was changed.";
    else if (block == EXTRA_RAM_BATTERY)
        text = "Charge the battery to change it.";
    else if (block == EXTRA_RAM_LOCKED)
        text = "Part of this radio's flash is locked, so it can't be changed.";
    else
        text = NULL;
    if (text != NULL)
        tall_wrap(222, FULL_9PT, 20, color_white, text);
    tall_footer(block != EXTRA_RAM_FREE ? NULL : on ? "Turn off" : "Turn on",
                "Back");
}
#endif

void _ui_drawSettingsReset2Defaults(ui_state_t* ui_state)
{
    (void) ui_state;

    static int drawcnt = 0;
    static long long lastDraw = 0;

    gfx_clearScreen();
    _ui_title(color_white, currentLanguage->resetToDefaults);

    // Make text flash yellow once every 1s
    color_t textcolor = drawcnt % 2 == 0 ? color_white : yellow_fab413;
    gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                  layout.horizontal_pad, layout.top_font,
                  TEXT_ALIGN_CENTER, textcolor, currentLanguage->toReset);
    gfx_printLine(2, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                  layout.horizontal_pad, layout.top_font,
                  TEXT_ALIGN_CENTER, textcolor, currentLanguage->pressEnterTwice);
#ifdef CONFIG_UI_TALL
    _ui_drawFooter("Reset", "Back");
#endif

    if((getTick() - lastDraw) > 1000)
    {
        drawcnt++;
        lastDraw = getTick();
    }

    drawcnt++;
}

void _ui_drawSettingsRadio(ui_state_t* ui_state)
{
    gfx_clearScreen();

    uint8_t item = _ui_radioItemAt(last_state.ui_screen,
                                   ui_state->menu_selected);

    // The group's name on the top bar; the setting's, its choices open
    char title[32];
    if (ui_state->picker)
        _ui_getRadioEntryName(title, sizeof(title), ui_state->menu_selected);
    else
        sniprintf(title, sizeof(title), "%s", _ui_radioGroupTitle());
    _ui_title(color_white, "%s", title);

    if (ui_state->picker)
    {
        pickerRow = ui_state->menu_selected;
        _ui_drawMenuList(ui_state->picker_sel, _ui_getPickerEntry);
        return;
    }

    // Handle the special case where a frequency is being input
    if ((item == R_OFFSET) && (ui_state->edit_mode))
    {
        char buf[17] = { 0 };
        uint16_t rect_width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
        uint16_t rect_height = (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h))/2;
        point_t rect_origin = {(CONFIG_SCREEN_WIDTH - rect_width) / 2,
                               (CONFIG_SCREEN_HEIGHT - rect_height) / 2};

        _ui_typeBox(rect_origin, rect_width, rect_height);

        // Print frequency with the most sensible unit
        char     prefix = ' ';
        uint32_t div    = 1;
        if(ui_state->new_offset >= 1000000)
        {
            prefix = 'M';
            div    = 1000000;
        }
        else if(ui_state->new_offset >= 1000)
        {
            prefix = 'k';
            div    = 1000;
        }

        // NOTE: casts are there only to squelch -Wformat warnings on the
        // sniprintf.
        sniprintf(buf, sizeof(buf), "%u.%u", (unsigned int)(ui_state->new_offset / div),
                                            (unsigned int)(ui_state->new_offset % div));
        stripTrailingZeroes(buf);

        gfx_printLine(1, 1, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.input_font,
                      TEXT_ALIGN_CENTER, color_white, "%s%cHz", buf, prefix);
    }
    else if ((ui_state->edit_mode) && _ui_radioItemIsText(item))
    {
        uint16_t rect_width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
        uint16_t rect_height = (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h))/2;
        point_t rect_origin = {(CONFIG_SCREEN_WIDTH - rect_width) / 2,
                               (CONFIG_SCREEN_HEIGHT - rect_height) / 2};

        gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.menu_font,
                      TEXT_ALIGN_LEFT, color_white,
                      settings_radio_items[item]);
        _ui_typeBox(rect_origin, rect_width, rect_height);
        gfx_printLine(1, 1, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, FONT_SIZE_8PT,
                      TEXT_ALIGN_CENTER, color_white, ui_state->new_meta_text);
        _ui_drawTypingCursor(ui_state, FONT_SIZE_8PT, ui_state->new_meta_text);
#ifdef CONFIG_UI_STATUS_BAR
        _ui_drawFooter("Set", "Cancel");
#endif
    }
    else if ((ui_state->edit_mode) && (item == R_CALLSIGN))
    {
        uint16_t rect_width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
        uint16_t rect_height = (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h))/2;
        point_t rect_origin = {(CONFIG_SCREEN_WIDTH - rect_width) / 2,
                               (CONFIG_SCREEN_HEIGHT - rect_height) / 2};

        gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                    layout.horizontal_pad, layout.menu_font,
                    TEXT_ALIGN_LEFT, color_white, currentLanguage->callsign);
        _ui_typeBox(rect_origin, rect_width, rect_height);
        gfx_printLine(1, 1, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.input_font,
                      TEXT_ALIGN_CENTER, color_white, ui_state->new_callsign);
        _ui_drawTypingCursor(ui_state, layout.input_font,
                             ui_state->new_callsign);
    }
    else
    {
        // Print radio settings entries
        _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getRadioEntryName,
                               _ui_getRadioValueName);
    }
}

void _ui_drawMacroTop()
{
    _ui_title(color_white, currentLanguage->macroMenu);
    if (macro_latched)
    {
        gfx_drawSymbol(layout.top_pos, layout.top_symbol_size, TEXT_ALIGN_LEFT,
                       color_white, SYMBOL_ALPHA_M_BOX_OUTLINE);
    }
    if(last_state.settings.gps_enabled)
    {
        if(last_state.gps_data.fix_quality > 0)
        {
            gfx_drawSymbol(layout.top_pos, layout.top_symbol_size, TEXT_ALIGN_RIGHT,
                           color_white, SYMBOL_CROSSHAIRS_GPS);
        }
        else
        {
            gfx_drawSymbol(layout.top_pos, layout.top_symbol_size, TEXT_ALIGN_RIGHT,
                           color_white, SYMBOL_CROSSHAIRS);
        }
    }
}

#ifdef CONFIG_UI_MACRO_GRID
/*
 * Shortcut menu laid out like the keypad: a 3 x 4 grid with, in each box,
 * the key, what it does and the current value. Keys that do nothing in the
 * current mode are left out, their box empty. Pairs of keys (tone down / up, brightness down /
 * up) share one box, their keys at either end. Up / Down change the
 * squelch while the menu is open.
 */

#define MACRO_ROWS 4
#define MACRO_COLS 3

static const color_t macro_line  = {45, 45, 45, 255};
static const color_t macro_label = {150, 150, 150, 255};

typedef struct
{
    uint8_t     col;
    uint8_t     row;
    uint8_t     span;       // Boxes wide
    const char *key;        // Key on the left, NULL for none
    const char *keyRight;   // Second key on the right, NULL for none
    const char *label;
    const char *value;      // NULL for none
    bool        active;
    int8_t      selected;   // Index in macro_menu_selected, -1 for none
}
macroCell_t;

static uint16_t macroColX(uint8_t col)
{
    return (uint16_t) ((CONFIG_SCREEN_WIDTH * col) / MACRO_COLS);
}

static uint16_t macroRowY(uint8_t row)
{
    return (uint16_t) ((CONFIG_SCREEN_HEIGHT * row) / MACRO_ROWS);
}

static void _ui_drawMacroCell(const ui_state_t *ui_state, const macroCell_t *c)
{
#ifdef CONFIG_UI_TALL
    (void) ui_state;
    tall_cell(c->col, c->row, c->span, c->key, c->keyRight,
              c->active ? c->label : NULL, c->value);
    return;
#endif
    uint16_t x = macroColX(c->col);
    uint16_t w = macroColX(c->col + c->span) - x;
    uint16_t y = macroRowY(c->row);
    uint16_t h = macroRowY(c->row + 1) - y;
    const uint16_t pad = 3;

    // Lines between the boxes, as on a keypad
    if((c->col + c->span) < MACRO_COLS)
    {
        point_t a = {(int16_t) (x + w - 1), (int16_t) y};
        point_t b = {(int16_t) (x + w - 1), (int16_t) (y + h - 1)};
        gfx_drawLine(a, b, macro_line);
    }
    if((c->row + 1) < MACRO_ROWS)
    {
        point_t a = {(int16_t) x, (int16_t) (y + h - 1)};
        point_t b = {(int16_t) (x + w - 1), (int16_t) (y + h - 1)};
        gfx_drawLine(a, b, macro_line);
    }

    // Nothing to do in this mode: an empty box, not a greyed out one
    if(!c->active)
        return;

#if defined(CONFIG_UI_NO_KEYBOARD)
    if((c->selected >= 0) && (c->selected == ui_state->macro_menu_selected))
    {
        point_t o = {(int16_t) x, (int16_t) y};
        gfx_drawRect(o, w - 1, h - 1, yellow_fab413, false);
    }
#else
    (void) ui_state;
#endif

    const fontSize_t small = FONT_SIZE_6PT;
    const fontSize_t large = FONT_SIZE_8PT;
    int16_t labelY = (int16_t) (y + pad + gfx_getFontHeight(small));
    int16_t valueY = (int16_t) (y + h - pad - 2);
    color_t keyColor   = yellow_fab413;
    color_t labelColor = macro_label;

    uint16_t labelLeft  = x + pad;
    uint16_t labelRight = x + w - pad;
    if(c->key != NULL)
    {
        point_t p = {(int16_t) (x + pad), labelY};
        gfx_print(p, small, TEXT_ALIGN_LEFT, keyColor, "%s", c->key);
        labelLeft += gfx_getTextWidth(small, c->key) + pad;
    }
    if(c->keyRight != NULL)
    {
        uint16_t kw = gfx_getTextWidth(small, c->keyRight);
        point_t p = {(int16_t) (x + w - pad - kw), labelY};
        gfx_print(p, small, TEXT_ALIGN_LEFT, keyColor, "%s", c->keyRight);
        labelRight -= kw + pad;
    }

    // A box with two keys centres its label between them
    uint16_t lw = gfx_getTextWidth(small, c->label);
    uint16_t lx = labelLeft;
    if((c->keyRight != NULL) && ((labelRight - labelLeft) > lw))
        lx = labelLeft + ((labelRight - labelLeft) - lw) / 2;
    point_t lp = {(int16_t) lx, labelY};
    gfx_print(lp, small, TEXT_ALIGN_LEFT, labelColor, "%s", c->label);

    if(c->value != NULL)
    {
        /* Too wide for its box (D-STAR): the small font */
        fontSize_t vf = large;
        uint16_t vw = gfx_getTextWidth(large, c->value);
        if(vw + 4 > w)
        {
            vf = small;
            vw = gfx_getTextWidth(small, c->value);
        }
        uint16_t vx = x + ((w > vw) ? (w - vw) / 2 : 0);
        point_t vp = {(int16_t) vx, valueY};
        gfx_print(vp, vf, TEXT_ALIGN_LEFT, color_white, "%s", c->value);
    }
}

static bool _ui_drawMacroGrid(ui_state_t *ui_state)
{
    // No title: the grid takes the whole screen, and the last box says
    // whether the side key is held or latched
    const channel_t *ch = &last_state.channel;
    bool fm = (ch->mode == OPMODE_FM);
    // Power for the modes that transmit: T only receives
    bool tx = fm;
#ifdef CONFIG_M17
    tx = tx || (ch->mode == OPMODE_M17);
#endif
#ifdef CONFIG_DMR_TX
    tx = tx || (ch->mode == OPMODE_DMR);
#endif
#ifdef CONFIG_NXDN_TX
    tx = tx || (ch->mode == OPMODE_NXDN);
#endif
#ifdef CONFIG_DPMR_TX
    tx = tx || (ch->mode == OPMODE_DPMR);
#endif
#ifdef CONFIG_P25_TX
    tx = tx || (ch->mode == OPMODE_P25);
#endif
#ifdef CONFIG_DV_TX
    tx = tx || (ch->mode == OPMODE_DSTAR) || (ch->mode == OPMODE_YSF);
#endif
    // 4: the width in FM, the timeslot received in DMR
    bool dmr = (ch->mode == OPMODE_DMR);
    const char *key4 = "width";

    char tone[12]  = "";
    char width[8]  = "";
    char power[8]  = "-";
    char light[8]  = "";
    char sql[8]    = "";
    const char *mode = "";

    uint16_t t = ctcss_tone[ch->fm.txTone];
    sniprintf(tone, sizeof(tone), "%u.%u", t / 10, t % 10);
    // 1: the tone on or off in FM; in DMR the colour code received, any or
    // one
    const char *key1 = "tone";
    const char *val1 =
        _ui_getToneEnabledString(ch->fm.txToneEn, ch->fm.rxToneEn, false);
    char rxcc[8] = "";
    bool cc1 = false;
#ifdef CONFIG_DMR_RX
    if(ch->mode == OPMODE_DMR)
    {
        cc1  = true;
        key1 = "rx cc";
        if(last_state.settings.dmrColourCode == 0)
            sniprintf(rxcc, sizeof(rxcc), "Any");
        else
            sniprintf(rxcc, sizeof(rxcc), "CC%u",
                      last_state.settings.dmrColourCode - 1);
        val1 = rxcc;
    }
#endif
#ifdef CONFIG_DPMR
    // dPMR: the channel code received, as DMR's colour code
    if(ch->mode == OPMODE_DPMR)
    {
        cc1  = true;
        key1 = "rx cc";
        if(last_state.settings.dpmrCode == 0)
            sniprintf(rxcc, sizeof(rxcc), "Any");
        else
            sniprintf(rxcc, sizeof(rxcc), "CC%u",
                      last_state.settings.dpmrCode - 1);
        val1 = rxcc;
    }
#endif
    // 2-/+3: the tone in FM, the colour code sent in DMR
    const char *key2 = "tone";
    bool cc = false;
#ifdef CONFIG_DMR_TX
    if(ch->mode == OPMODE_DMR)
    {
        cc   = true;
        key2 = "tx cc";
        sniprintf(tone, sizeof(tone), "CC%u",
                  dmrTx_colourCode(last_state.settings.dmrTxCc));
    }
#endif
    sniprintf(width, sizeof(width), "%s",
              (ch->bandwidth == BW_25) ? "25k" : "12.5k");
#ifdef CONFIG_DMR_RX
    if(dmr)
    {
        static const char *const slots[] = { "both", "TS1", "TS2" };
        key4 = "rx slot";
        sniprintf(width, sizeof(width), "%s",
                  slots[last_state.settings.dmrSlotFilter % 3]);
    }
#else
    dmr = false;
#endif
    sniprintf(sql, sizeof(sql), "%u", last_state.settings.sqlLevel);

    if(ch->power > 0)
        _ui_powerText(power, sizeof(power), ch->power, "W");

    switch(ch->mode)
    {
        case OPMODE_FM:    mode = "FM";    break;
        case OPMODE_DMR:   mode = "DMR";   break;
#ifdef CONFIG_NXDN_RX
        case OPMODE_NXDN:  mode = "NXDN";  break;
#endif
#ifdef CONFIG_P25_RX
        case OPMODE_P25:   mode = "P25";   break;
#endif
#ifdef CONFIG_M17
        case OPMODE_M17:   mode = "M17";   break;
#endif
#ifdef CONFIG_TETRA
        case OPMODE_TETRA: mode = "TETRA"; break;
#endif
#ifdef CONFIG_DSTAR
        case OPMODE_DSTAR: mode = "D-STAR"; break;
#endif
#ifdef CONFIG_YSF
        case OPMODE_YSF:   mode = "YSF";   break;
#endif
#ifdef CONFIG_DPMR
        case OPMODE_DPMR:  mode = "dPMR";  break;
#endif
        default: break;
    }

    bool hasLight = false;
#ifdef CONFIG_SCREEN_BRIGHTNESS
    hasLight = true;
    sniprintf(light, sizeof(light), "%u%%", state.settings.brightness);
#endif

    const macroCell_t cells[] =
    {
        {0, 0, 1, "1", NULL, key1, val1, fm || cc1, 0},
        {1, 0, 2, "2-", "+3", key2, tone, fm || cc, 1},
        {0, 1, 1, "4", NULL, key4, width, fm || dmr, 3},
        {1, 1, 1, "5", NULL, "mode", mode, true, 4},
        {2, 1, 1, "6", NULL, "power", power, tx, 5},
        {0, 2, 2, "7-", "+8", "light", light, hasLight, 6},
        {2, 2, 1, "9", NULL, "keypad",
         ui_state->input_locked ? "unlock" : "lock", true, 8},
        {0, 3, 1, NULL, NULL, "squelch", sql, fm, -1},
#if defined(CONFIG_SPECTRUM) && defined(CONFIG_TETRA_LOG)
        // 0: the spectrum view in FM, else sending the TETRA log
        {1, 3, 1, "0", NULL, fm ? "scope" : "log", fm ? "band" : "send",
         true, -1},
#elif defined(CONFIG_SPECTRUM)
        {1, 3, 1, "0", NULL, "scope", "band", fm, -1},
#elif defined(CONFIG_TETRA_LOG)
        {1, 3, 1, "0", NULL, "log", "send", true, -1},
#else
        {1, 3, 1, NULL, NULL, "", NULL, false, -1},
#endif
        {2, 3, 1, NULL, NULL, "side key",
         macro_latched ? "latched" : "held", true, -1},
    };

#ifdef CONFIG_UI_TALL
    // Nothing of the screen behind it: the grid covers it all
    gfx_clearScreen();
#endif
    for(size_t i = 0; i < sizeof(cells) / sizeof(cells[0]); i++)
        _ui_drawMacroCell(ui_state, &cells[i]);

    return true;
}
#endif // CONFIG_UI_MACRO_GRID

bool _ui_drawMacroMenu(ui_state_t* ui_state)
{
#ifdef CONFIG_UI_MACRO_GRID
    return _ui_drawMacroGrid(ui_state);
#endif
    // Header
    _ui_drawMacroTop();
    // First row
    if (last_state.channel.mode == OPMODE_FM)
    {
/*
 * If we have a keyboard installed draw all numbers, otherwise draw only the
 * currently selected number.
 */
#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 0)
#endif  // CONFIG_UI_NO_KEYBOARD
            gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_LEFT,
                      yellow_fab413, "1");
        if (last_state.channel.mode == OPMODE_FM)
        {
            char encdec_str[9]  = {0};
            sniprintf(encdec_str, 9, "  %s",
                    _ui_getToneEnabledString(last_state.channel.fm.txToneEn,
                                             last_state.channel.fm.rxToneEn,
                                             true));

            gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_LEFT,
                      color_white, encdec_str);
            uint16_t tone = ctcss_tone[last_state.channel.fm.txTone];
            gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_LEFT,
                      color_white, "       %d.%d", (tone / 10), (tone % 10));
#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 1)
#endif // CONFIG_UI_NO_KEYBOARD
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  yellow_fab413, "2");
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  color_white,   "       T-");
    }
#ifdef CONFIG_M17
    else if (last_state.channel.mode == OPMODE_M17)
    {
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_LEFT,
                  yellow_fab413, "1");
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_LEFT,
                  color_white, "          ");
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  yellow_fab413, "2");
    }
#endif
#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 2)
#endif  // CONFIG_UI_NO_KEYBOARD
            gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_RIGHT,
                      yellow_fab413, "3        ");
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_RIGHT,
                  color_white, " T+");
    }
#ifdef CONFIG_M17
    else if (last_state.channel.mode == OPMODE_M17)
    {
        char encdec_str[9] = "        ";
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  color_white, encdec_str);
    }
#endif

    // Second row
    // Calculate symmetric second row position, line2_pos is asymmetric like main screen
    point_t pos_2 = {layout.line1_pos.x, layout.line1_pos.y +
                    (layout.line3_large_pos.y - layout.line1_pos.y)/2};

#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 3)
#endif // CONFIG_UI_NO_KEYBOARD
    gfx_print(pos_2, layout.top_font, TEXT_ALIGN_LEFT,
              yellow_fab413, "4");

    if (last_state.channel.mode == OPMODE_FM)
    {
        char bw_str[12] = { 0 };
        switch (last_state.channel.bandwidth)
        {
            case BW_12_5:
                sniprintf(bw_str, 12, "  BW12.5");
                break;
            case BW_25:
                sniprintf(bw_str, 12, "  BW   25");
                break;
        }

        gfx_print(pos_2, layout.top_font, TEXT_ALIGN_LEFT,
                  color_white, bw_str);
    }
#ifdef CONFIG_M17
    else if (last_state.channel.mode == OPMODE_M17)
    {
        gfx_print(pos_2, layout.top_font, TEXT_ALIGN_LEFT,
                  color_white, "       ");

    }
#endif

#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 4)
#endif // CONFIG_UI_NO_KEYBOARD
    gfx_print(pos_2, layout.top_font, TEXT_ALIGN_CENTER,
              yellow_fab413, "5");

    char mode_str[12] = "";
    switch(last_state.channel.mode)
    {
        case OPMODE_FM:
            gfx_print(pos_2, layout.top_font, TEXT_ALIGN_CENTER, color_white, "         FM");
            break;
        case OPMODE_DMR:
            gfx_print(pos_2, layout.top_font, TEXT_ALIGN_CENTER, color_white, "          DMR");
            break;
#ifdef CONFIG_NXDN_RX
        case OPMODE_NXDN:
            gfx_print(pos_2, layout.top_font, TEXT_ALIGN_CENTER, color_white, "         NXDN");
            break;
#endif
#ifdef CONFIG_P25_RX
        case OPMODE_P25:
            gfx_print(pos_2, layout.top_font, TEXT_ALIGN_CENTER, color_white, "          P25");
            break;
#endif
#ifdef CONFIG_DPMR
        case OPMODE_DPMR:
            gfx_print(pos_2, layout.top_font, TEXT_ALIGN_CENTER, color_white, "         dPMR");
            break;
#endif
#ifdef CONFIG_M17
        case OPMODE_M17:
            gfx_print(pos_2, layout.top_font, TEXT_ALIGN_CENTER, color_white, "          M17");
            break;
#endif
#ifdef CONFIG_TETRA
        case OPMODE_TETRA:
            gfx_print(pos_2, layout.top_font, TEXT_ALIGN_CENTER, color_white, "          T");
            break;
#endif
    }

    gfx_print(pos_2, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, mode_str);

#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 5)
#endif // CONFIG_UI_NO_KEYBOARD
    gfx_print(pos_2, layout.top_font, TEXT_ALIGN_RIGHT,
              yellow_fab413, "6        ");

    // Compute x.y format for TX power avoiding to pull in floating point math.
    // Remember that power is expressed in mW!
    unsigned int power_int = (last_state.channel.power / 1000);
    unsigned int power_dec = (last_state.channel.power % 1000) / 100;

    if (power_dec == 0)
    {
        // Print power output as an integer without a decimal (i.e "5W")
        gfx_print(pos_2, layout.top_font, TEXT_ALIGN_RIGHT,
                  color_white, "%dW", power_int);
    }
    else
    {
        // Smaller font to fit larger strings on screen (i.e "2.5W")
        gfx_print(pos_2, layout.top_font - 1, TEXT_ALIGN_RIGHT,
                  color_white, "%d.%dW", power_int, power_dec);
    }

    // Third row
#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 6)
#endif // CONFIG_UI_NO_KEYBOARD
    gfx_print(layout.line3_large_pos, layout.top_font, TEXT_ALIGN_LEFT,
              yellow_fab413, "7");
#ifdef CONFIG_SCREEN_BRIGHTNESS
    gfx_print(layout.line3_large_pos, layout.top_font, TEXT_ALIGN_LEFT,
              color_white, "  B-");
    gfx_print(layout.line3_large_pos, layout.top_font, TEXT_ALIGN_LEFT,
              color_white, "       %5d",
              state.settings.brightness);
#endif

#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 7)
#endif // CONFIG_UI_NO_KEYBOARD
    gfx_print(layout.line3_large_pos, layout.top_font, TEXT_ALIGN_CENTER,
              yellow_fab413, "8");
#ifdef CONFIG_SCREEN_BRIGHTNESS
    gfx_print(layout.line3_large_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, "        B+");
#endif

#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 8)
#endif // CONFIG_UI_NO_KEYBOARD
    gfx_print(layout.line3_large_pos, layout.top_font, TEXT_ALIGN_RIGHT,
              yellow_fab413, "9        ");
    if( ui_state->input_locked == true )
        gfx_print(layout.line3_large_pos, layout.top_font, TEXT_ALIGN_RIGHT,
                  color_white, "Unlk");
    else
        gfx_print(layout.line3_large_pos, layout.top_font, TEXT_ALIGN_RIGHT,
                    color_white, "Lck");

    // Draw S-meter bar
    _ui_drawMainBottom();
    return true;
}

/*
 * Custom Keys > Key map: what each key does on the main screens, in the
 * mode in use. Up / Down scroll it.
 */
struct keyMapLine {
    const char *key;
    const char *does;
};

#define KEY_MAP_MAX 32

#ifdef CONFIG_UI_TALL
#define KEYMAP_P1 KEYROW_P1
#define KEYMAP_P1_LONG KEYROW_P1_LONG
#define KEYMAP_P2 KEYROW_P2
#define KEYMAP_P2_LONG KEYROW_P2_LONG
#define KEYMAP_RED KEYROW_RED
#define KEYMAP_RED_LONG KEYROW_RED_LONG
#else
#define KEYMAP_P1 "P1"
#define KEYMAP_P1_LONG "Long P1"
#define KEYMAP_P2 "P2"
#define KEYMAP_P2_LONG "Long P2"
#define KEYMAP_RED "Red"
#define KEYMAP_RED_LONG "Long Red"
#endif

/** The key map's lines for the mode in use: @return how many */
static uint8_t _ui_keyMap(struct keyMapLine *l)
{
    uint8_t n = 0;
    uint8_t mode = last_state.channel.mode;
    bool fm = (mode == OPMODE_FM);
#define KM(k, d) do { if (n < KEY_MAP_MAX) { l[n].key = k; l[n].does = d; n++; } } while (0)

    KM("Green", "Menu");
    if (!fm)
        KM("Red in call", "Stop the call");
    KM("Up/Down", "Freq / channel");
    KM("1-9", "Type freq / ch.");
    KM("Long 1-9", "Its shortcut");
    KM("0", (mode == OPMODE_TETRA) ? "Calls list" : "Call history");
    if (fm)
        KM("Long 0", "Scan");
    else if (mode == OPMODE_TETRA)
        KM("Long 0", "Best signal");
    else
        KM("Long 0", "Scan / sites");

    if (mode == OPMODE_TETRA) {
        KM("#", "Next filter");
        KM("*", "Prev. filter");
        KM("Long #", "Hold talkgroup");
        KM("Long *", "Call / signal");
    } else if (mode == OPMODE_DMR) {
        KM("#", "RX timeslot");
        KM("*", "CC filter");
        KM("Long *", "Fast copy");
    } else if (mode == OPMODE_DPMR) {
        KM("*", "CC filter");
#ifdef CONFIG_FAST_COPY_ALL
        KM("Long *", "Fast copy");
    } else if (mode == OPMODE_DSTAR || mode == OPMODE_YSF) {
        KM("Long *", "Fast copy");
#endif
    } else if (mode == OPMODE_NXDN || mode == OPMODE_P25) {
        KM("# / *", "TG filter");
        if (mode == OPMODE_NXDN)
            KM("Long #", "Strongest ch.");
        KM("Long *", "Fast copy");
    } else if (fm) {
#ifdef CONFIG_SCAN
        if (last_state.settings.dwEnabled && last_state.settings.dwFreq != 0)
#ifdef CONFIG_NO_TX
            KM("* / #", "Pick A / B");
#else
            KM("* / #", "TX on A / B");
#endif
#endif
        KM("Long *", "Fast copy");
    }

#ifdef CONFIG_PROG_KEYS
#ifdef CONFIG_P1_KEY
    KM(KEYMAP_P1, p2Names[settings_p1Short(&last_state.settings)]);
    if (settings_keyLong(last_state.settings.p1Long) != P2_NONE)
        KM(KEYMAP_P1_LONG, p2Names[settings_keyLong(last_state.settings.p1Long)]);
#endif
    KM(KEYMAP_P2, p2Names[last_state.settings.p2Key % P2_KEYS]);
    if (settings_keyLong(last_state.settings.p2Long) != P2_NONE)
        KM(KEYMAP_P2_LONG, p2Names[settings_keyLong(last_state.settings.p2Long)]);
    else if (last_state.settings.p2Key == P2_REPLAY)
        KM(KEYMAP_P2_LONG, "Stop replay");
    KM(KEYMAP_RED, p2Names[settings_redShort(&last_state.settings)]);
    if (settings_redLong(&last_state.settings) != P2_NONE)
        KM(KEYMAP_RED_LONG, p2Names[settings_redLong(&last_state.settings)]);
#endif

#ifdef CONFIG_MEMZONE
    KM("Left/Right", "Zone");
#elif defined(CONFIG_CHLIST)
    if (chlist_zoneCount() > 0)
        KM("Long Up/Down", "Zone");
#endif
    KM("Side+5", "Change mode");
    if (fm) {
        KM("Side+1", "CTCSS mode");
        KM("Side+2/3", "Tone down / up");
        KM("Side+4", "Bandwidth");
    } else if (mode == OPMODE_DMR) {
        KM("Side+1", "RX colour code");
        KM("Side+2/3", "TX colour code");
    }
    KM("Side+6", "Power");
    KM("Side+7/8", "Brightness");
    KM("Side+9", "Key lock");
    if (fm)
        KM("Side+0", "Spectrum");
    KM("Long side", "Latch shortcuts");
#undef KM
    return n;
}

uint8_t _ui_keyMapLines(void)
{
    struct keyMapLine l[KEY_MAP_MAX];
    return _ui_keyMap(l);
}

#ifdef CONFIG_UI_TALL
void _ui_drawKeyMap(ui_state_t *ui_state)
{
    static const color_t keyColor = { 255, 200, 90, 255 };
    struct keyMapLine l[KEY_MAP_MAX];
    const uint8_t n = _ui_keyMap(l);
    const int pitch = 19;
    const uint8_t rows = (TALL_FOOT_Y - TALL_LIST_Y) / pitch;
    uint8_t first = ui_state->picker_sel;

    gfx_clearScreen();
    tall_title(color_white, "Key map");
    if (n <= rows)
        first = 0;
    else if (first > n - rows)
        first = n - rows;
    for (uint8_t r = 0; r < rows && first + r < n; r++) {
        const int y = TALL_LIST_Y + 15 + r * pitch;
        gfxFull_text(TALL_LEFT, y, FULL_8PT, TEXT_ALIGN_LEFT, keyColor,
                     l[first + r].key);
        gfxFull_text(92, y, FULL_8PT, TEXT_ALIGN_LEFT, color_white,
                     l[first + r].does);
    }
    tall_footer(NULL, "Back");
}
#else
void _ui_drawKeyMap(ui_state_t *ui_state)
{
    static const color_t keyColor = { 255, 200, 90, 255 };
    struct keyMapLine l[KEY_MAP_MAX];
    uint8_t n = _ui_keyMap(l);

    gfx_clearScreen();
    _ui_title(color_white,
              "Key map");

    const fontSize_t font = FONT_SIZE_6PT;
    const uint16_t rowH = 11;
#ifdef CONFIG_UI_TALL
    uint16_t top = layout.top_h + 17; // Under the title's line
#else
    uint16_t top = layout.top_h + 12;
#endif
#ifdef CONFIG_UI_STATUS_BAR
    uint16_t bottom = UI_FOOTER_Y - 2;
#else
    uint16_t bottom = CONFIG_SCREEN_HEIGHT - layout.bottom_h;
#endif
    uint8_t rows = (uint8_t)((bottom - top) / rowH + 1);
    uint8_t first = ui_state->picker_sel;
    if (n > rows && first > n - rows)
        first = n - rows;
    if (n <= rows)
        first = 0;

    for (uint8_t r = 0; r < rows && first + r < n; r++) {
        point_t pos = { layout.horizontal_pad, (uint16_t)(top + r * rowH) };
        gfx_print(pos, font, TEXT_ALIGN_LEFT, keyColor, "%s", l[first + r].key);
        pos.x = 58;
        gfx_print(pos, font, TEXT_ALIGN_LEFT, color_white, "%s",
                  l[first + r].does);
    }
#ifdef CONFIG_UI_STATUS_BAR
    _ui_drawFooter(NULL, "Back");
#endif
}
#endif
