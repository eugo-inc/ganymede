/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for libwebp: crop transparency; calls WebPConfigInit(), WebPPictureInit(), WebPPictureImportRGBA(), WebPMemoryWriterInit().
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <webp/decode.h>
#include <webp/encode.h>

enum { WIDTH = 128, HEIGHT = 160, LEFT = 10, CROP_WIDTH = 60, FILTER_HORIZONTAL = 1 };

/* Few alpha levels, so the encoder stores a palette. */
static uint8_t alpha_at(int pattern, int x, int y) {
    switch (pattern) {
        case 0: return (uint8_t)(y * 37 % 11 * 23);
        case 1: return (uint8_t)(y % 7 * 40);
        case 2: return (uint8_t)((x / 9 + y) % 3 * 100 + 20);
        default: return (uint8_t)((x * 3 + y * 5) / 16 % 6 * 51);
    }
}

static size_t encode(int pattern, int alpha_filtering, int smooth, uint8_t **bytes) {
    static uint8_t rgba[WIDTH * HEIGHT * 4];
    WebPConfig config;
    WebPPicture picture;
    WebPMemoryWriter writer;
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++) {
            uint8_t *pixel = rgba + 4 * (y * WIDTH + x);
            pixel[0] = (uint8_t)x;
            pixel[1] = (uint8_t)y;
            pixel[2] = 90;
            pixel[3] = smooth ? (uint8_t)(y * 255 / (HEIGHT - 1)) : alpha_at(pattern, x, y);
        }
    if (!WebPConfigInit(&config) || !WebPPictureInit(&picture)) exit(90);
    config.alpha_filtering = alpha_filtering;
    picture.width = WIDTH;
    picture.height = HEIGHT;
    if (!WebPPictureImportRGBA(&picture, rgba, WIDTH * 4)) exit(91);
    WebPMemoryWriterInit(&writer);
    picture.writer = WebPMemoryWrite;
    picture.custom_ptr = &writer;
    if (!WebPEncode(&config, &picture)) exit(92);
    WebPPictureFree(&picture);
    *bytes = writer.mem;
    return writer.size;
}

/* The filter the encoder chose for the alpha plane: bits 2 and 3 of the ALPH chunk's first byte. */
static int alpha_filter(const uint8_t *data, size_t size) {
    for (size_t at = 12; at + 9 < size;) {
        const uint32_t length = data[at + 4] | data[at + 5] << 8 | data[at + 6] << 16 | (uint32_t)data[at + 7] << 24;
        if (memcmp(data + at, "ALPH", 4) == 0) return data[at + 8] >> 2 & 3;
        at += 8 + length + (length & 1);
    }
    return -1;
}

static uint8_t *decode(const uint8_t *data, size_t size, int top, int height, int scaled_height) {
    WebPDecoderConfig config;
    if (!WebPInitDecoderConfig(&config)) exit(93);
    config.output.colorspace = MODE_RGBA;
    if (height != 0) {
        config.options.use_cropping = 1;
        config.options.crop_left = LEFT;
        config.options.crop_top = top;
        config.options.crop_width = CROP_WIDTH;
        config.options.crop_height = height;
    }
    if (scaled_height != 0) {
        config.options.use_scaling = 1;
        config.options.scaled_width = 16;
        config.options.scaled_height = scaled_height;
    }
    if (WebPDecode(data, size, &config) != VP8_STATUS_OK) exit(94);
    const int row = config.output.width * 4;
    uint8_t *pixels = malloc((size_t)row * config.output.height);
    if (pixels == NULL) exit(95);
    for (int y = 0; y < config.output.height; y++) memcpy(pixels + (size_t)y * row, config.output.u.RGBA.rgba + (size_t)y * config.output.u.RGBA.stride, row);
    WebPFreeDecBuffer(&config.output);
    return pixels;
}

int main(void) {
    int crops = 0, wrong_crops = 0, horizontal_files = 0, wrong_shrinks = 0;
    for (int pattern = 0; pattern < 4; pattern++)
        for (int filtering = 0; filtering < 3; filtering++) {
            uint8_t *data;
            const size_t size = encode(pattern, filtering, 0, &data);
            uint8_t *whole = decode(data, size, 0, 0, 0);
            horizontal_files += alpha_filter(data, size) == FILTER_HORIZONTAL;
            for (int top = 0; top <= 120; top += 12) {
                uint8_t *part = decode(data, size, top, 36, 0);
                int is_wrong = 0;
                for (int y = 0; y < 36; y++)
                    for (int x = 0; x < CROP_WIDTH; x++)
                        is_wrong |= part[4 * (y * CROP_WIDTH + x) + 3] != whole[4 * ((y + top) * WIDTH + LEFT + x) + 3];
                crops++;
                wrong_crops += is_wrong;
                free(part);
            }
            free(whole);
            WebPFree(data);
        }
    if (horizontal_files == 0) {
        fprintf(stderr, "libwebp: no picture of this test uses the horizontal alpha filter any more, so it proves nothing\n");
        return 2;
    }
    uint8_t *data;
    const size_t size = encode(0, 1, 1, &data);
    for (int height = 5; height <= 80; height += 5) {
        uint8_t *small = decode(data, size, 0, 0, height);
        for (int y = 0; y < height; y++) {
            const double error = small[4 * (y * 16) + 3] - (y + 0.5) / height * 255;
            wrong_shrinks += error > 4 || error < -4;
        }
        free(small);
    }
    WebPFree(data);
    if (wrong_crops != 0 || wrong_shrinks != 0) {
        fprintf(stderr, "libwebp: %d of %d cropped pictures and %d rows of the shrunk ones have the wrong transparency\n", wrong_crops, crops, wrong_shrinks);
        return 1;
    }
    printf("libwebp: %d cropped pictures (%d files with the horizontal filter) and 16 shrunk ones have the right transparency\n", crops, horizontal_files);
    return 0;
}
