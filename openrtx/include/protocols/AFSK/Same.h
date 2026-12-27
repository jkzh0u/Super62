/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SAME_H
#define SAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "protocols/AFSK/Afsk.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * SAME: the headers sent before the alerts on the weather channels of the US
 * and Canada (47 CFR 11.31), three times over.
 *
 *   ZCZC-ORG-EEE-PSSCCC-PSSCCC+TTTT-JJJHHMM-LLLLLLLL-
 */
#define SAME_AREAS 31
#define SAME_MAX 268

struct sameAlert {
    char origin[4];            /**< Who asked for it: WXR, CIV, ... */
    char event[4];             /**< What: TOR, SVR, RWT, ... */
    char station[9];           /**< Who sends it */
    uint8_t areas;
    uint32_t area[SAME_AREAS]; /**< PSSCCC as a number */
    uint16_t minutes;          /**< How long it holds */
    uint16_t day;              /**< Issued: day of the year, UTC */
    uint8_t hour, minute;
    bool unsure; /**< Heard once only, not compared with a repeat */
};

enum sameResult { SAME_NONE, SAME_ALERT, SAME_END };

struct same {
    struct afsk tones;
    struct afskClock clock;
    uint16_t bits;
    uint8_t count;
    bool synced;
    uint8_t dashes; /* Since the + */
    uint8_t bad;    /* Characters that can't be */
    bool plus;
    uint8_t bursts; /* Kept in text */
    uint8_t told;   /* enum sameResult: more like it are its repeats */
    uint32_t quiet; /* Samples since the last one ended */
    uint16_t length[3];
    char text[3][SAME_MAX];
};

void same_init(struct same *s);

/** Take a sample at AFSK_RATE. @param alert: filled in for SAME_ALERT. */
enum sameResult same_sample(struct same *s, float sample,
                            struct sameAlert *alert);

/** Read a header. @return false if it is not a whole one. */
bool same_parse(const char *text, size_t length, struct sameAlert *alert);

/** @return the event in words, NULL if it is not known */
const char *same_event(const char *code);

/** @return whether it is a test or a practice, not a real alert */
bool same_isTest(const char *code);

/** @return in words who asked for the alert */
const char *same_origin(const struct sameAlert *alert);

/** An area as text: the state and the county's number, or the bare code */
void same_area(char *text, size_t size, const struct sameAlert *alert,
               uint8_t index);

#ifdef __cplusplus
}
#endif

#endif /* SAME_H */
