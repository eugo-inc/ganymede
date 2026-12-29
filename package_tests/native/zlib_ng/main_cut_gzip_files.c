/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for zlib_ng: cut gzip files; calls gzopen(), gzwrite(), gzclose(), ftruncate().
 */

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <zlib.h>

#define PART_BYTES 300u

int main(void) {
    static unsigned char input[PART_BYTES], back[2 * PART_BYTES + 8];
    static const char words[] = "the quick brown fox jumps over the lazy dog ";
    unsigned state = 1;
    for (size_t i = 0; i < PART_BYTES; i++) {
        state = state * 1103515245u + 12345u;
        input[i] = (unsigned char)(words[i % (sizeof words - 1)] + ((state >> 16) % 40 == 0));
    }
    char path[] = "/tmp/demo_zlib_ng_cut_XXXXXX";
    const int descriptor = mkstemp(path);
    if (descriptor < 0) {
        perror("mkstemp");
        return 2;
    }
    long first_part = 0;
    for (int part = 0; part < 2; part++) {
        gzFile file = gzopen(path, part == 0 ? "wb6" : "ab6");
        if (file == NULL || gzwrite(file, input, PART_BYTES) != (int)PART_BYTES || gzclose(file) != Z_OK) {
            fprintf(stderr, "part %d of the file was not written\n", part + 1);
            unlink(path);
            return 2;
        }
        if (part == 0) first_part = (long)lseek(descriptor, 0, SEEK_END);
    }
    int silent = 0, reads = 0;
    /* From one byte short down to one byte of the second part. */
    for (long bytes = (long)lseek(descriptor, 0, SEEK_END) - 1; bytes > first_part; bytes--) {
        if (ftruncate(descriptor, bytes) != 0) return 2;
        for (unsigned piece = 1; piece <= sizeof back; piece += 7, reads++) {
            gzFile file = gzopen(path, "rb");
            if (file == NULL) return 2;
            int got, error = Z_OK;
            unsigned long total = 0;
            while ((got = gzread(file, back, piece)) > 0) total += (unsigned long)got;
            (void)gzerror(file, &error);
            const int closed = gzclose(file);
            if (got == 0 && error == Z_OK && closed == Z_OK && silent++ < 5)
                fprintf(stderr, "a gzip file cut %ld bytes into its second part, read %u at a time: %lu bytes, no error\n",
                        bytes - first_part, piece, total);
        }
    }
    close(descriptor);
    unlink(path);
    if (silent != 0 || reads == 0) {
        fprintf(stderr, "zlib_ng %s: %d of %d reads of cut gzip files saw no error\n", zlibVersion(), silent, reads);
        return 1;
    }
    printf("zlib_ng cut-file probe OK: %s\n", zlibVersion());
    return 0;
}
