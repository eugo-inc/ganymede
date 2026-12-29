/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for xxhash: xxh32 stream; calls XXH32_createState(), XXH32_reset(), XXH32_update(), XXH32_digest().
 */

#include <xxhash.h>
#include <stdio.h>

enum { SIZE = 1000 };
static const unsigned long long EXPECTED_SUM = 2097726650888ull;

int main(void)
{
    static const size_t pieces[] = { 1, 3, 4, 15, 16, 17, 64, 333, SIZE };
    static unsigned char data[SIZE];
    XXH32_state_t* const state = XXH32_createState();
    unsigned random = 2463534242u;
    unsigned long long sum = 0;
    int wrong = 0;

    if (state == NULL) return 2;
    for (int i = 0; i < SIZE; i++) {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        data[i] = (unsigned char)(random >> 24);
    }
    for (size_t length = 0; length <= SIZE; length++) {
        XXH32_hash_t const whole = XXH32(data, length, 7);
        sum += whole;
        for (size_t p = 0; p < sizeof(pieces) / sizeof(pieces[0]); p++) {
            XXH32_reset(state, 7);
            for (size_t at = 0; at < length; at += pieces[p])
                XXH32_update(state, data + at, length - at < pieces[p] ? length - at : pieces[p]);
            if (XXH32_digest(state) != whole) {
                wrong++;
                if (wrong <= 5) fprintf(stderr, "XXH32: %zu bytes in pieces of %zu: another result\n", length, pieces[p]);
            }
        }
    }
    XXH32_freeState(state);
    if (wrong != 0 || sum != EXPECTED_SUM) {
        fprintf(stderr, "XXH32: %d of 9009 streams wrong, sum %llu\n", wrong, sum);
        return 1;
    }
    printf("XXH32: 9009 streams right, sum %llu\n", sum);
    return 0;
}
