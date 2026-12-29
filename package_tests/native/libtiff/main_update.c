/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for libtiff: update; calls TIFFOpen(), TIFFSetField(), TIFFWriteBufferSetup(), TIFFWriteScanline().
 */

#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <tiffio.h>
#include <unistd.h>

enum { WIDTH = 512, HEIGHT = 1024, SIDE = 16 };

static uint8_t pixel(uint32_t x, uint32_t y) {
    uint32_t s = 0x9E3779B9u * (y + 1) + x * 2654435761u;
    s ^= s >> 13;
    return (uint8_t)((s * 1664525u) >> 24);
}

static TIFF *start(const char *path, const char *mode, uint32_t width, uint32_t height, int compression) {
    TIFF *t = TIFFOpen(path, mode);
    if (t == NULL) exit(90);
    TIFFSetField(t, TIFFTAG_IMAGEWIDTH, width);
    TIFFSetField(t, TIFFTAG_IMAGELENGTH, height);
    TIFFSetField(t, TIFFTAG_BITSPERSAMPLE, 8);
    TIFFSetField(t, TIFFTAG_SAMPLESPERPIXEL, 1);
    TIFFSetField(t, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_MINISBLACK);
    TIFFSetField(t, TIFFTAG_COMPRESSION, compression);
    return t;
}

static int checkpoint_in_a_strip(const char *path, int compression) {
    uint8_t row[WIDTH];
    int wrong = 0;
    TIFF *t = start(path, "w", WIDTH, HEIGHT, compression);
    TIFFSetField(t, TIFFTAG_ROWSPERSTRIP, HEIGHT);
    TIFFWriteBufferSetup(t, NULL, 8192);
    for (uint32_t y = 0; y < HEIGHT; y++) {
        for (uint32_t x = 0; x < WIDTH; x++) row[x] = pixel(x, y);
        if (TIFFWriteScanline(t, row, y, 0) != 1) return HEIGHT;
        if (y == HEIGHT / 2 && TIFFCheckpointDirectory(t) != 1) return HEIGHT;
    }
    TIFFClose(t);
    t = TIFFOpen(path, "r");
    if (t == NULL) return HEIGHT;
    for (uint32_t y = 0; y < HEIGHT; y++) {
        int bad = TIFFReadScanline(t, row, y, 0) != 1;
        for (uint32_t x = 0; x < WIDTH && !bad; x++) bad = row[x] != pixel(x, y);
        wrong += bad;
    }
    TIFFClose(t);
    return wrong;
}

static int rewritten_strip_survives(const char *path) {
    uint8_t flat[256] = {0}, ramp[256], back[256] = {0};
    for (int i = 0; i < 256; i++) ramp[i] = (uint8_t)i;
    TIFF *t = start(path, "w", 256, 1, COMPRESSION_LZW);
    TIFFWriteEncodedStrip(t, 0, flat, 256);
    TIFFClose(t);
    t = TIFFOpen(path, "r+");
    if (t == NULL || TIFFWriteEncodedStrip(t, 0, ramp, 256) != 256) return 0;
    TIFFSetField(t, TIFFTAG_COPYRIGHT, "a new tag, so that the directory grows");
    if (TIFFWriteDirectory(t) != 1) return 0;
    TIFFClose(t);
    t = TIFFOpen(path, "r");
    if (t == NULL) return 0;
    const int is_right = TIFFReadEncodedStrip(t, 0, back, 256) == 256 && memcmp(back, ramp, 256) == 0;
    TIFFClose(t);
    return is_right;
}

/* Two tiles; the recorded size of the second one is then set to 1 TiB, and the file padded to 3 MiB. */
static void write_damaged_file(const char *path) {
    uint8_t tile[SIDE * SIDE], bytes[8192];
    memset(tile, 17, sizeof tile);
    TIFF *t = start(path, "w8l", 2 * SIDE, SIDE, COMPRESSION_PACKBITS);
    TIFFSetField(t, TIFFTAG_TILEWIDTH, SIDE);
    TIFFSetField(t, TIFFTAG_TILELENGTH, SIDE);
    TIFFWriteRawTile(t, 0, tile, sizeof tile);
    TIFFWriteRawTile(t, 1, tile, sizeof tile);
    TIFFClose(t);
    FILE *f = fopen(path, "rb+");
    if (f == NULL) exit(91);
    const uint64_t size = fread(bytes, 1, sizeof bytes - 16, f);
    uint64_t directory, entries;
    memcpy(&directory, bytes + 8, 8);
    memcpy(&entries, bytes + directory, 8);
    for (uint64_t i = 0; i < entries; i++) {
        uint8_t *entry = bytes + directory + 8 + i * 20;
        const uint16_t type = TIFF_LONG8;
        const uint64_t count = 2, sizes[2] = {sizeof tile, (uint64_t)1 << 40};
        uint16_t tag;
        memcpy(&tag, entry, 2);
        if (tag != TIFFTAG_TILEBYTECOUNTS) continue;
        memcpy(entry + 2, &type, 2);
        memcpy(entry + 4, &count, 8);
        memcpy(entry + 12, &size, 8);
        memcpy(bytes + size, sizes, 16);
    }
    rewind(f);
    fwrite(bytes, 1, size + 16, f);
    fclose(f);
    if (truncate(path, 3 << 20) != 0) exit(92);
}

static long long size_after_updating_the_damaged_file(const char *path) {
    uint8_t tile[SIDE * SIDE];
    struct rlimit limit;
    struct stat info;
    memset(tile, 34, sizeof tile);
    signal(SIGXFSZ, SIG_IGN);
    getrlimit(RLIMIT_FSIZE, &limit);
    limit.rlim_cur = 64 << 20;
    setrlimit(RLIMIT_FSIZE, &limit);
    TIFF *t = TIFFOpen(path, "r+");
    if (t == NULL || TIFFWriteRawTile(t, 0, tile, sizeof tile) != sizeof tile) exit(93);
    if (TIFFWriteRawTile(t, 1, tile, sizeof tile) != -1) return -1;
    if (stat(path, &info) != 0) exit(94);
    TIFFClose(t);
    return (long long)info.st_size;
}

int main(void) {
    char path[] = "/tmp/demo_libtiff_update_XXXXXX.tif";
    int fd = mkstemps(path, 4), failures = 0;
    if (fd < 0) return 95;
    close(fd);
    TIFFSetWarningHandler(NULL);
    TIFFSetErrorHandler(NULL);

    const int compressions[] = {COMPRESSION_NONE, COMPRESSION_LZW, COMPRESSION_ADOBE_DEFLATE, COMPRESSION_ZSTD};
    for (int i = 0; i < 4; i++) {
        const int wrong = checkpoint_in_a_strip(path, compressions[i]);
        if (wrong != 0) {
            fprintf(stderr, "libtiff: a checkpoint in a strip (compression %d) loses %d of %d rows\n", compressions[i], wrong, HEIGHT);
            failures++;
        }
    }
    if (!rewritten_strip_survives(path)) {
        fprintf(stderr, "libtiff: a strip rewritten in an 'r+' file cannot be read after a tag was added\n");
        failures++;
    }
    write_damaged_file(path);
    const long long size = size_after_updating_the_damaged_file(path);
    if (size != 3 << 20) {
        fprintf(stderr, "libtiff: updating a damaged 3 MiB file made it %lld bytes\n", size);
        failures++;
    }
    unlink(path);
    if (failures == 0) printf("libtiff: written in stages, updated and damaged files keep their rows\n");
    return failures;
}
