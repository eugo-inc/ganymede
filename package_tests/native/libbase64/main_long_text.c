/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for libbase64: long text; calls base64_encode(), base64_decode().
 */

#include <libbase64.h>
#include <stdio.h>
#include <string.h>

enum { PLAIN = 30000, TEXT = 40000 };

static char plain[PLAIN], text[TEXT], back[PLAIN + 64];

int main(void) {
    size_t length = 0;
    for (size_t i = 0; i < PLAIN; i++) {
        plain[i] = (char)(unsigned char)((i * 131 + 7) & 0xff);
    }
    base64_encode(plain, PLAIN, text, &length, 0);
    if (length != TEXT) {
        fprintf(stderr, "base64_encode: length %zu, expected %d\n", length, TEXT);
        return 1;
    }
    if (base64_decode(text, TEXT, back, &length, 0) != 1 || length != PLAIN || memcmp(back, plain, PLAIN) != 0) {
        fprintf(stderr, "base64_decode: a good text of %d characters did not come back right\n", TEXT);
        return 1;
    }

    /* The last character of every group of four but the last group, one after the other. */
    int accepted = 0;
    for (size_t at = 3; at < TEXT - 1; at += 4) {
        const char kept = text[at];
        text[at] = '=';
        if (base64_decode(text, TEXT, back, &length, 0) == 1) {
            accepted++;
        }
        text[at] = kept;
    }
    if (accepted != 0) {
        fprintf(stderr, "base64_decode: %d of %d damaged texts were taken for good ones\n", accepted, TEXT / 4 - 1);
        return 1;
    }

    printf("libbase64 long text OK: %d characters, %d damaged texts refused\n", TEXT, TEXT / 4 - 1);
    return 0;
}
