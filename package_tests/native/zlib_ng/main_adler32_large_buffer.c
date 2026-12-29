/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for zlib_ng: adler32 large buffer; calls memfd_create(), adler32(), deflate(), deflateEnd().
 */

#define _GNU_SOURCE

#include <zlib.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

/* zlib-ng.h and zlib.h cannot be included together, so the one libz-ng function used here is declared by hand. */
extern uint32_t zng_adler32_z(uint32_t adler, const uint8_t *buf, size_t len);

#define BLOCK ((size_t)2 << 20)
#define GIB ((size_t)1 << 30)
#define MAPPED (4 * GIB + 2 * BLOCK)

#define REQUIRE(condition, ...) \
    do { if (!(condition)) { fprintf(stderr, "FAILED: " __VA_ARGS__); fputc('\n', stderr); exit(1); } } while (0)

/* Adler-32 by its definition: two sums modulo 65521, one byte at a time. One 2 MiB block is summed once and then
 * applied for every repeat, so the expected value uses no zlib code and no long loop. */
static uint32_t expected_adler32(const uint8_t *block, size_t len) {
    uint64_t sum = 0, weighted = 0, a = 1, b = 0;
    for (size_t i = 0; i < BLOCK; ++i) {
        sum = (sum + block[i]) % 65521;
        weighted = (weighted + (uint64_t)((BLOCK - i) % 65521) * block[i]) % 65521;
    }
    for (size_t repeat = 0; repeat < len / BLOCK; ++repeat) {
        b = (b + (BLOCK % 65521) * a + weighted) % 65521;
        a = (a + sum) % 65521;
    }
    for (size_t i = 0; i < len % BLOCK; ++i) {
        a = (a + block[i]) % 65521;
        b = (b + a) % 65521;
    }
    return (uint32_t)((b << 16) | a);
}

int main(void) {
    int fd = memfd_create("demo_zlib_ng_probe", MFD_CLOEXEC);
    REQUIRE(fd >= 0 && ftruncate(fd, (off_t)BLOCK) == 0, "could not make the 2 MiB file in memory");
    uint8_t *data = mmap(NULL, MAPPED, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    REQUIRE(data != MAP_FAILED, "could not reserve %zu bytes of addresses", MAPPED);
    for (size_t offset = 0; offset < MAPPED; offset += BLOCK)
        REQUIRE(mmap(data + offset, BLOCK, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0) == data + offset,
                "could not map the block at offset %zu", offset);

    /* 1. A known answer of zlib 1.3.1, for 2^31 + 16 bytes that are all 1. It also checks expected_adler32 itself. */
    memset(data, 1, BLOCK);
    const size_t long_length = 2 * GIB + 16;
    const uLong checksum = adler32(1, data, (uInt)long_length);
    REQUIRE(expected_adler32(data, long_length) == 0x40ff807aU, "the probe's own expected_adler32 is wrong");
    REQUIRE(checksum == 0x40ff807aUL, "adler32 of 2^31 + 16 ones is 0x%08lx, not zlib 1.3.1's 0x40ff807a", checksum);

    /* 2. A zlib stream of more than 2 GiB, decompressed in one call. The output goes onto the same 2 MiB. */
    uLong packed_size = 32 << 20;
    uint8_t *packed = malloc(packed_size);
    z_stream stream;
    memset(&stream, 0, sizeof(stream));
    REQUIRE(packed != NULL && deflateInit(&stream, 1) == Z_OK, "deflateInit failed");
    stream.next_in = data;
    stream.avail_in = (uInt)long_length;
    stream.next_out = packed;
    stream.avail_out = (uInt)packed_size;
    int rc = deflate(&stream, Z_FINISH);
    REQUIRE(rc == Z_STREAM_END, "deflate answered %d", rc);
    packed_size = stream.total_out;
    deflateEnd(&stream);
    memset(&stream, 0, sizeof(stream));
    REQUIRE(inflateInit(&stream) == Z_OK, "inflateInit failed");
    stream.next_in = packed;
    stream.avail_in = (uInt)packed_size;
    stream.next_out = data;
    stream.avail_out = (uInt)long_length + 64;
    rc = inflate(&stream, Z_FINISH);
    REQUIRE(rc == Z_STREAM_END && stream.total_out == long_length,
            "inflate of a good stream of 2^31 + 16 bytes answered %d (%s) after %lu bytes", rc,
            stream.msg ? stream.msg : "no message", stream.total_out);
    inflateEnd(&stream);
    free(packed);

    /* 3. Bytes that differ, at an address that is not aligned, over 2 GiB and over 4 GiB, through both libraries. */
    for (size_t i = 0; i < BLOCK; ++i)
        data[i] = (uint8_t)((i * 2654435761U) >> 13);
    const size_t lengths[] = {3 * GIB + 12345, 4 * GIB - 1, 4 * GIB + BLOCK + 100};
    for (size_t i = 0; i < sizeof(lengths) / sizeof(lengths[0]); ++i) {
        const size_t len = lengths[i];
        const uint32_t expected = expected_adler32(data, len);
        const uint32_t ours = (uint32_t)adler32_z(1, data, len), native = zng_adler32_z(1, data, len);
        REQUIRE(ours == expected, "adler32_z of %zu bytes is 0x%08x, not 0x%08x", len, ours, expected);
        REQUIRE(native == expected, "zng_adler32_z of %zu bytes is 0x%08x, not 0x%08x", len, native, expected);
        const uint32_t split = (uint32_t)adler32_z(adler32_z(1, data + 7, GIB), data + 7 + GIB, len - GIB);
        REQUIRE(adler32_z(1, data + 7, len) == split, "adler32_z of %zu bytes from an odd address differs", len);
        REQUIRE(crc32_z(0, data, len) == crc32_z(crc32_z(0, data, GIB + 3), data + GIB + 3, len - GIB - 3),
                "crc32_z of %zu bytes differs from the crc of its two parts", len);
    }

    printf("zlib_ng large-buffer probe OK: adler32 of 2^31 + 16 ones = 0x%08lx, stream of %zu bytes inflated\n",
           checksum, long_length);
    return 0;
}
