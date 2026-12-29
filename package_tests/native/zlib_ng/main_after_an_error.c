/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for zlib_ng: after an error; calls gzopen(), gzwrite(), gzerror(), gzclearerr().
 */

#include <zlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REQUIRE(condition, ...) \
    do { if (!(condition)) { fprintf(stderr, "FAILED: " __VA_ARGS__); fputc('\n', stderr); exit(1); } } while (0)

#define PART ((size_t)1 << 20)

static void a_failed_write_leaves_other_memory_alone(void) {
    /* One block of three parts: the caller's buffer is the middle one, the outer two are watched. */
    unsigned char *block = malloc(3 * PART);
    REQUIRE(block != NULL, "no memory");
    memset(block, 0x11, 3 * PART);
    unsigned int seed = 1;
    for (size_t i = PART; i < 2 * PART; ++i) {
        seed = seed * 1103515245U + 12345U;
        block[i] = (unsigned char)(seed >> 16);
    }
    /* Every write to /dev/full fails with "no space left on device". */
    gzFile file = gzopen("/dev/full", "wb");
    REQUIRE(file != NULL, "could not open /dev/full");
    int error = Z_OK;
    const int written = gzwrite(file, block + PART, (unsigned int)PART);
    gzerror(file, &error);
    REQUIRE(written == 0 && error == Z_ERRNO, "the write to a full disk answered %d with error %d", written, error);
    gzclearerr(file);
    unsigned char small[4096];
    memset(small, 0x77, sizeof(small));
    gzwrite(file, small, sizeof(small));
    size_t changed = 0;
    for (size_t i = 0; i < PART; ++i)
        changed += (block[i] != 0x11) + (block[2 * PART + i] != 0x11);
    REQUIRE(changed == 0, "a write after a failed one changed %zu bytes that are not zlib's", changed);
    gzclose(file);
    free(block);
}

static void a_reset_stream_packs_right(void) {
    enum { SIZE = 200000 };
    static unsigned char data[SIZE], packed[2 * SIZE], back[SIZE];
    unsigned int seed = 7;
    for (size_t i = 0; i < SIZE; ++i) {
        seed = seed * 1103515245U + 12345U;
        data[i] = (unsigned char)("the quick brown fox "[i % 20] + ((seed >> 16) % 40 == 0));
    }
    for (int level = 1; level <= 9; ++level)
        for (unsigned int first = 100; first <= 100000; first *= 10) {
            z_stream stream;
            memset(&stream, 0, sizeof(stream));
            REQUIRE(deflateInit(&stream, level) == Z_OK, "deflateInit failed");
            stream.next_in = data;
            stream.avail_in = first;
            stream.next_out = packed;
            stream.avail_out = sizeof(packed);
            deflate(&stream, Z_NO_FLUSH); /* given up here */
            REQUIRE(deflateReset(&stream) == Z_OK, "deflateReset failed");
            stream.next_in = data;
            stream.avail_in = SIZE;
            stream.next_out = packed;
            stream.avail_out = sizeof(packed);
            REQUIRE(deflate(&stream, Z_FINISH) == Z_STREAM_END, "deflate did not finish at level %d", level);
            uLongf size = SIZE;
            const int rc = uncompress(back, &size, packed, stream.total_out);
            deflateEnd(&stream);
            REQUIRE(rc == Z_OK && size == SIZE && memcmp(back, data, SIZE) == 0,
                    "level %d: a stream packed after a reset (%u bytes given up) cannot be read back: %d", level, first, rc);
        }
}

int main(void) {
    a_failed_write_leaves_other_memory_alone();
    a_reset_stream_packs_right();
    printf("zlib_ng %s after-an-error probe OK\n", zlibVersion());
    return 0;
}
