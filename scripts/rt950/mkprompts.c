/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Codes speech for the TETRA speech decoder (OpenACELP), for mkprompts.py,
 * which builds and runs this: 16 bit samples at 8 kHz come in, frames of 18
 * bytes for 30 ms go out. The encoder starts afresh, so that a word can follow
 * any other. With a file name, what the decoder makes of it goes there.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "openacelp.h"

int main(int argc, char **argv)
{
    static oa_enc_t enc;
    static oa_dec_t dec;
    int16_t pcm[OA_FRAME_SAMPLES];
    uint8_t bits[OA_FRAME_BITS], frame[OA_FRAME_BYTES];
    FILE *check = argc > 1 ? fopen(argv[1], "wb") : NULL;
    size_t n;

    oa_enc_init(&enc, &oa_tables_tetra);
    oa_dec_init(&dec, &oa_tables_tetra);
    while ((n = fread(pcm, 2, OA_FRAME_SAMPLES, stdin)) > 0) {
        memset(pcm + n, 0, (OA_FRAME_SAMPLES - n) * 2);
        oa_enc_frame(&enc, pcm, bits);
        oa_bits_to_bytes(bits, frame);
        fwrite(frame, 1, sizeof(frame), stdout);
        if (check != NULL) {
            oa_dec_frame(&dec, bits, 0, pcm);
            fwrite(pcm, 2, OA_FRAME_SAMPLES, check);
        }
    }
    if (check != NULL)
        fclose(check);
    return 0;
}
