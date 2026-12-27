/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Call signs in Morse (protocols/Morse/Morse.h): made-up audio at several
 * speeds and tones, noise, and keying that is no call sign.
 */

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>
#include "protocols/Morse/Morse.h"

/* Codes of what the tests send */
static const char *code(char c)
{
    static const char *const letters[] = {
        ".-",   "-...", "-.-.", "-..",  ".",    "..-.", "--.",
        "....", "..",   ".---", "-.-",  ".-..", "--",   "-.",
        "---",  ".--.", "--.-", ".-.",  "...",  "-",    "..-",
        "...-", ".--",  "-..-", "-.--", "--.."
    };
    static const char *const digits[] = {
        "-----", ".----", "..---", "...--", "....-",
        ".....", "-....", "--...", "---..", "----."
    };
    if (c == '/')
        return "-..-.";
    return (c >= '0' && c <= '9') ? digits[c - '0'] : letters[c - 'A'];
}

/* The call signs read from a text sent as a tone, or from the first `part`
 * of its audio */
static std::string hear(const std::string &text, unsigned wpm, double hz,
                        int noise = 0, double part = 1.0)
{
    const double unit = 1.2 / wpm;
    std::vector<int16_t> audio;
    double t = 0, end = 0;
    auto add = [&](bool on, double units) {
        for (end += units * unit; t < end; t += 1.0 / MORSE_RATE) {
            double v = on ? 4000 * sin(2 * M_PI * hz * t) : 0;
            if (noise != 0)
                v += rand() % (2 * noise) - noise;
            audio.push_back((int16_t)v);
        }
    };
    srand(1);
    add(false, 1.0 / unit);
    for (char c : text) {
        if (c == ' ') {
            add(false, 4);
            continue;
        }
        for (const char *e = code(c); *e != '\0'; e++) {
            add(true, *e == '.' ? 1 : 3);
            add(false, 1);
        }
        add(false, 2);
    }
    const size_t keyed = audio.size();
    add(false, 2.0 / unit);
    if (part < 1.0)
        audio.resize((size_t)(keyed * part));

    struct morse m;
    morse_init(&m);
    char id[MORSE_ID_MAX];
    std::string got;
    if (morse_feed(&m, audio.data(), audio.size(), id))
        got = id;
    if (morse_flush(&m, id))
        got += id;
    return got;
}

TEST_CASE("Call signs are read at any speed and tone", "[morse]")
{
    for (unsigned wpm : { 10, 12, 18, 25, 30 })
        for (double hz : { 400, 620, 800, 975, 1200 }) {
            INFO(wpm << " wpm, " << hz << " Hz");
            REQUIRE(hear("DE VE3ABC", wpm, hz) == "VE3ABC");
        }
    REQUIRE(hear("WQAB123", 18, 700) == "WQAB123");
    REQUIRE(hear("DE G4ZZZ/P", 18, 700) == "G4ZZZ/P");
    REQUIRE(hear("DE VE3ABC", 20, 800, 1500) == "VE3ABC");
}

TEST_CASE("What is no call sign is not shown", "[morse]")
{
    REQUIRE(hear("HELLO WORLD", 18, 700) == "");
    REQUIRE(hear("73 73", 18, 700) == "");
    REQUIRE(hear("33ABC", 18, 700) == "");
    REQUIRE(hear("VE3ANE6", 18, 700) == "");
    /* Unless it comes twice */
    REQUIRE(hear("ABC", 18, 700) == "");
    REQUIRE(hear("ABC ABC", 18, 700) == "ABC");
}

TEST_CASE("Audio that stops inside a call sign gives no part of it", "[morse]")
{
    for (double part = 0.3; part < 0.9; part += 0.01) {
        INFO(part);
        REQUIRE(hear("VE3ABC", 18, 700, 0, part) == "");
    }
}

TEST_CASE("Noise and a steady tone are nothing", "[morse]")
{
    struct morse m;
    morse_init(&m);
    char id[MORSE_ID_MAX];
    std::vector<int16_t> audio(MORSE_RATE * 60);
    srand(2);
    for (auto &v : audio)
        v = (int16_t)(rand() % 8000 - 4000);
    REQUIRE_FALSE(morse_feed(&m, audio.data(), audio.size(), id));
    for (size_t i = 0; i < audio.size(); i++)
        audio[i] = (int16_t)(4000 * sin(2 * M_PI * 1000 * i / MORSE_RATE));
    REQUIRE_FALSE(morse_feed(&m, audio.data(), audio.size(), id));
    REQUIRE_FALSE(morse_flush(&m, id));
}
