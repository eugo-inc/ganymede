/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for libtiff: jbig; calls mkstemps(), TIFFOpen(), TIFFSetField(), TIFFWriteEncodedStrip().
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tiffio.h>
#include <unistd.h>

#define CHECK(condition)                                                                                    \
    do {                                                                                                    \
        if (!(condition)) {                                                                                 \
            fprintf(stderr, "libtiff JBIG test FAILED at line %d: %s\n", __LINE__, #condition);             \
            return 1;                                                                                       \
        }                                                                                                   \
    } while (0)

#define WIDTH 1000U
#define HEIGHT 300U
#define BYTES_PER_ROW ((WIDTH + 7U) / 8U)
#define PICTURE_BYTES ((size_t)BYTES_PER_ROW * HEIGHT)

static unsigned char picture[PICTURE_BYTES];
static unsigned char copy[PICTURE_BYTES];

static void draw(void) {
    uint32_t noise = 2463534242U;
    for (uint32_t y = 0; y < HEIGHT; y++) {
        for (uint32_t x = 0; x < WIDTH; x++) {
            unsigned int is_black = x < 4U || y < 4U || x >= WIDTH - 4U || y >= HEIGHT - 4U || (x + 2U * y) % 37U < 3U;
            if (x >= 400U && x < 500U && y >= 100U && y < 200U) {
                noise ^= noise << 13U;
                noise ^= noise >> 17U;
                noise ^= noise << 5U;
                is_black = noise & 1U;
            }
            if (is_black != 0U) {
                picture[(size_t)y * BYTES_PER_ROW + x / 8U] |= (unsigned char)(0x80U >> (x % 8U));
            }
        }
    }
}

int main(void) {
    char path[] = "/tmp/demo_libtiff_jbig_XXXXXX.tif";
    const int descriptor = mkstemps(path, 4);
    CHECK(descriptor >= 0);
    close(descriptor);

    draw();

    TIFF *out = TIFFOpen(path, "w");
    CHECK(out != NULL);
    CHECK(TIFFSetField(out, TIFFTAG_IMAGEWIDTH, WIDTH) == 1);
    CHECK(TIFFSetField(out, TIFFTAG_IMAGELENGTH, HEIGHT) == 1);
    CHECK(TIFFSetField(out, TIFFTAG_BITSPERSAMPLE, 1) == 1);
    CHECK(TIFFSetField(out, TIFFTAG_SAMPLESPERPIXEL, 1) == 1);
    CHECK(TIFFSetField(out, TIFFTAG_ROWSPERSTRIP, HEIGHT) == 1);
    CHECK(TIFFSetField(out, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_MINISWHITE) == 1);
    CHECK(TIFFSetField(out, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG) == 1);
    CHECK(TIFFSetField(out, TIFFTAG_COMPRESSION, COMPRESSION_JBIG) == 1);
    CHECK(TIFFWriteEncodedStrip(out, 0, picture, (tmsize_t)PICTURE_BYTES) == (tmsize_t)PICTURE_BYTES);
    TIFFClose(out);

    TIFF *in = TIFFOpen(path, "r");
    CHECK(in != NULL);
    uint16_t compression = 0;
    CHECK(TIFFGetField(in, TIFFTAG_COMPRESSION, &compression) == 1);
    CHECK(compression == COMPRESSION_JBIG);
    const uint64_t packed_bytes = TIFFRawStripSize64(in, 0);
    CHECK(packed_bytes > 0 && packed_bytes < PICTURE_BYTES / 2);
    for (int pass = 0; pass < 2; pass++) {
        memset(copy, 0, sizeof(copy));
        CHECK(TIFFReadEncodedStrip(in, 0, copy, (tmsize_t)PICTURE_BYTES) == (tmsize_t)PICTURE_BYTES);
        CHECK(memcmp(picture, copy, PICTURE_BYTES) == 0);
    }
    TIFFClose(in);
    unlink(path);

    printf("libtiff JBIG test OK: %u by %u pixels, %zu bytes packed to %llu and read back twice\n", WIDTH, HEIGHT,
           PICTURE_BYTES, (unsigned long long)packed_bytes);
    return 0;
}
