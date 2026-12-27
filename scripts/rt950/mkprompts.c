/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Codes a word for the voice prompts, for mkprompts.py, which builds and runs
 * this: 16 bit samples at 8 kHz come in, Speex narrowband frames of 20 ms with
 * a variable bit rate go out, one after the other to a whole byte. Each word is
 * coded afresh, so that it can follow any other.
 *
 * mkprompts QUALITY [FILE]: what the decoder makes of it goes to the file.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <speex/speex.h>

#define FRAME 160

extern const SpeexMode speex_nb_mode;

int main(int argc, char **argv)
{
    static int16_t pcm[FRAME * 1000];
    static char bytes[1 << 16];
    float quality = argc > 1 ? (float)atof(argv[1]) : 3.0f;
    spx_int32_t on = 1, effort = 10, ahead = 0, rate = 8000;
    SpeexBits bits;

    void *enc = speex_encoder_init(&speex_nb_mode);
    speex_encoder_ctl(enc, SPEEX_SET_SAMPLING_RATE, &rate);
    speex_encoder_ctl(enc, SPEEX_SET_VBR, &on);
    speex_encoder_ctl(enc, SPEEX_SET_VBR_QUALITY, &quality);
    speex_encoder_ctl(enc, SPEEX_SET_COMPLEXITY, &effort);
    speex_encoder_ctl(enc, SPEEX_GET_LOOKAHEAD, &ahead);
    speex_bits_init(&bits);

    size_t n = fread(pcm, 2, FRAME * 990, stdin);
    size_t frames = (n + (size_t)ahead + FRAME - 1) / FRAME;
    for (size_t i = 0; i < frames; i++)
        speex_encode_int(enc, &pcm[i * FRAME], &bits);
    speex_bits_insert_terminator(&bits);
    int size = speex_bits_write(&bits, bytes, sizeof(bytes));
    fwrite(bytes, 1, (size_t)size, stdout);

    if (argc > 2) {
        FILE *f = fopen(argv[2], "wb");
        void *dec = speex_decoder_init(&speex_nb_mode);
        int16_t out[FRAME];
        speex_bits_read_from(&bits, bytes, size);
        while (speex_decode_int(dec, &bits, out) == 0)
            fwrite(out, 2, FRAME, f);
        fclose(f);
    }
    return 0;
}
