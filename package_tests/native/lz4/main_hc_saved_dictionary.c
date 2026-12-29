/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for lz4: hc saved dictionary; calls LZ4_createStreamHC(), LZ4_resetStreamHC_fast(), LZ4_loadDictHC(), LZ4_attach_HC_dictionary().
 */

#include <lz4.h>
#include <lz4hc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { DICTIONARY_SIZE = 16 * 1024, BLOCK_SIZE = 1000 };

/* Bytes with no repeats worth finding, always the same ones. */
static void fill(unsigned char* bytes, size_t size)
{
    unsigned state = 2463534242u;
    for (size_t i = 0; i < size; i++) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        bytes[i] = (unsigned char)(state >> 24);
    }
}

int main(void)
{
    static const int levels[][2] = { { 2, 2 }, { 2, 9 }, { 9, 9 }, { 10, 10 }, { 12, 12 } };
    static const int saves[] = { 0, 3, 500, 999, BLOCK_SIZE };
    static unsigned char raw[DICTIONARY_SIZE + BLOCK_SIZE];
    static char saved[2 * BLOCK_SIZE];
    static char decoded[DICTIONARY_SIZE + 2 * BLOCK_SIZE];
    static char first[LZ4_COMPRESSBOUND(BLOCK_SIZE)];
    static char second[LZ4_COMPRESSBOUND(BLOCK_SIZE)];
    int runs = 0;
    int wrong = 0;
    int large = 0;

    fill(raw, sizeof(raw));
    const char* const dictionary = (const char*)raw;
    const char* const block = dictionary + DICTIONARY_SIZE;

    for (size_t l = 0; l < sizeof(levels) / sizeof(levels[0]); l++) {
        for (size_t s = 0; s < sizeof(saves) / sizeof(saves[0]); s++) {
            LZ4_streamHC_t* const dictionary_stream = LZ4_createStreamHC();
            LZ4_streamHC_t* const stream = LZ4_createStreamHC();
            LZ4_streamDecode_t decoder;
            if (dictionary_stream == NULL || stream == NULL) {
                fprintf(stderr, "lz4: no memory for a stream\n");
                return 2;
            }
            LZ4_resetStreamHC_fast(dictionary_stream, levels[l][1]);
            LZ4_loadDictHC(dictionary_stream, dictionary, DICTIONARY_SIZE);
            LZ4_resetStreamHC_fast(stream, levels[l][0]);
            LZ4_attach_HC_dictionary(stream, dictionary_stream);

            const int first_size = LZ4_compress_HC_continue(stream, block, first, BLOCK_SIZE, (int)sizeof(first));
            const int kept = LZ4_saveDictHC(stream, saved, saves[s]);
            /* The second block repeats the end of the dictionary, so a match into the dictionary is the best one. */
            char* const next = saved + kept;
            memcpy(next, dictionary + DICTIONARY_SIZE - BLOCK_SIZE, BLOCK_SIZE);
            const int second_size = LZ4_compress_HC_continue(stream, next, second, BLOCK_SIZE, (int)sizeof(second));

            memcpy(decoded, dictionary, DICTIONARY_SIZE);
            LZ4_setStreamDecode(&decoder, decoded, DICTIONARY_SIZE);
            const int got_first = LZ4_decompress_safe_continue(
                &decoder, first, decoded + DICTIONARY_SIZE, first_size, BLOCK_SIZE);
            const int got_second = LZ4_decompress_safe_continue(
                &decoder, second, decoded + DICTIONARY_SIZE + BLOCK_SIZE, second_size, BLOCK_SIZE);
            runs++;
            if (first_size <= 0 || second_size <= 0 || got_first != BLOCK_SIZE || got_second != BLOCK_SIZE
                || memcmp(decoded + DICTIONARY_SIZE, block, BLOCK_SIZE) != 0
                || memcmp(decoded + DICTIONARY_SIZE + BLOCK_SIZE, next, BLOCK_SIZE) != 0) {
                wrong++;
                fprintf(stderr, "lz4: level %d, dictionary level %d, %d of %d bytes saved: the second block does not come back (%d of %d bytes%s)\n",
                    levels[l][0], levels[l][1], kept, BLOCK_SIZE, got_second, BLOCK_SIZE,
                    got_second == BLOCK_SIZE ? ", other ones" : "");
            }
            if (kept == BLOCK_SIZE && second_size >= BLOCK_SIZE / 4) {
                large++;
                fprintf(stderr, "lz4: level %d: a full save lost the dictionary (%d bytes)\n", levels[l][0], second_size);
            }
            LZ4_freeStreamHC(stream);
            LZ4_freeStreamHC(dictionary_stream);
        }
    }
    if (wrong != 0 || large != 0) {
        fprintf(stderr, "lz4 %s: %d of %d streams came back wrong, %d full saves lost the dictionary\n",
            LZ4_versionString(), wrong, runs, large);
        return 1;
    }
    printf("lz4 %s: %d streams with an attached dictionary and a saved one came back right\n", LZ4_versionString(), runs);
    return 0;
}
