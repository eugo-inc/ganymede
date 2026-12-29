/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for xxhash: xxh3 stream; calls XXH3_createState(), XXH3_64bits(), XXH3_64bits_withSeed(), XXH3_64bits_withSecret().
 */

#include <xxhash.h>
#include <stdio.h>

enum { SIZE = 9000, SECRET_SIZE = 200 };
static const unsigned long long EXPECTED_SUM = 13157561462713375008ull;
static const XXH64_hash_t SEED = 0x9E3779B97F4A7C15ull;

int main(void)
{
    static const size_t pieces[] = { 1, 63, 64, 65, 256, 257, 1000, 4096, SIZE };
    enum { PIECES = sizeof(pieces) / sizeof(pieces[0]) };
    static unsigned char bytes[SIZE + 1], secret[SECRET_SIZE];
    const unsigned char* const data = bytes + 1; /* an odd address */
    XXH3_state_t* const narrow = XXH3_createState();
    XXH3_state_t* const wide = XXH3_createState();
    unsigned random = 2463534242u;
    unsigned long long sum = 0;
    int streams = 0, wrong = 0;

    if (narrow == NULL || wide == NULL) return 2;
    for (int i = 0; i < SIZE + 1 + SECRET_SIZE; i++) {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        *(i <= SIZE ? &bytes[i] : &secret[i - SIZE - 1]) = (unsigned char)(random >> 24);
    }
    for (size_t length = 0; length <= SIZE; length += length < 1100 ? 1 : 79) {
        for (int way = 0; way < 3; way++) {
            XXH64_hash_t const one = way == 0   ? XXH3_64bits(data, length)
                                     : way == 1 ? XXH3_64bits_withSeed(data, length, SEED)
                                                : XXH3_64bits_withSecret(data, length, secret, SECRET_SIZE);
            XXH128_hash_t const two = way == 0   ? XXH3_128bits(data, length)
                                      : way == 1 ? XXH3_128bits_withSeed(data, length, SEED)
                                                 : XXH3_128bits_withSecret(data, length, secret, SECRET_SIZE);
            sum += one ^ (two.low64 + 3 * two.high64);
            for (size_t p = 0; p < PIECES; p++) {
                if (way == 0) { XXH3_64bits_reset(narrow); XXH3_128bits_reset(wide); }
                if (way == 1) { XXH3_64bits_reset_withSeed(narrow, SEED); XXH3_128bits_reset_withSeed(wide, SEED); }
                if (way == 2) {
                    XXH3_64bits_reset_withSecret(narrow, secret, SECRET_SIZE);
                    XXH3_128bits_reset_withSecret(wide, secret, SECRET_SIZE);
                }
                for (size_t at = 0; at < length; at += pieces[p]) {
                    size_t const now = length - at < pieces[p] ? length - at : pieces[p];
                    XXH3_64bits_update(narrow, data + at, now);
                    XXH3_128bits_update(wide, data + at, now);
                }
                streams++;
                if (XXH3_64bits_digest(narrow) != one || !XXH128_isEqual(XXH3_128bits_digest(wide), two)) {
                    wrong++;
                    if (wrong <= 5) fprintf(stderr, "XXH3, way %d: %zu bytes in pieces of %zu: another result\n", way, length, pieces[p]);
                }
            }
        }
    }
    XXH3_freeState(narrow);
    XXH3_freeState(wide);
    if (wrong != 0 || sum != EXPECTED_SUM) {
        fprintf(stderr, "XXH3: %d of %d streams wrong, sum %llu\n", wrong, streams, sum);
        return 1;
    }
    printf("XXH3: %d streams right, sum %llu\n", streams, sum);
    return 0;
}
