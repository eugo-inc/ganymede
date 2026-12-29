/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for x265: encode x265; calls x265_api_get().
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <x265.h>

#define WIDTH 320
#define HEIGHT 240
#define FRAMES 8

int main(void) {
    static const int depths[3] = {8, 10, 12};
    for (int i = 0; i < 3; ++i) {
        const x265_api *api = x265_api_get(depths[i]);
        if (api == NULL || api->bit_depth != depths[i]) {
            fprintf(stderr, "x265_api_get(%d) returned %s\n", depths[i], api == NULL ? "NULL" : "another bit depth");
            return 1;
        }
    }
    const x265_api *api = x265_api_get(10);
    x265_param *param = api->param_alloc();
    if (param == NULL || api->param_default_preset(param, "ultrafast", NULL) < 0) {
        fprintf(stderr, "10-bit: parameter set-up failed\n");
        return 1;
    }
    param->sourceWidth = WIDTH;
    param->sourceHeight = HEIGHT;
    param->fpsNum = 24;
    param->fpsDenom = 1;
    param->internalCsp = X265_CSP_I420;
    param->logLevel = X265_LOG_ERROR;
    x265_encoder *encoder = api->encoder_open(param);
    if (encoder == NULL) {
        fprintf(stderr, "10-bit: encoder_open failed\n");
        return 1;
    }
    x265_picture *picture = api->picture_alloc();
    api->picture_init(param, picture);
    static uint16_t planes[3][WIDTH * HEIGHT];
    picture->bitDepth = 10;
    for (int plane = 0; plane < 3; ++plane) {
        picture->planes[plane] = planes[plane];
        picture->stride[plane] = (plane ? WIDTH / 2 : WIDTH) * (int)sizeof(uint16_t);
    }
    long total_bytes = 0;
    x265_nal *nals;
    uint32_t nal_count;
    for (int frame = 0; frame <= FRAMES; ++frame) {
        if (frame < FRAMES) {
            for (int plane = 0; plane < 3; ++plane) {
                int plane_width = plane ? WIDTH / 2 : WIDTH, plane_height = plane ? HEIGHT / 2 : HEIGHT;
                for (int y = 0; y < plane_height; ++y)
                    for (int x = 0; x < plane_width; ++x)
                        planes[plane][y * plane_width + x] = (uint16_t)(plane ? 512 : ((x + y + 4 * frame) & 0x3FF));
            }
            picture->pts = frame;
        }
        int result;
        do {
            result = api->encoder_encode(encoder, &nals, &nal_count, frame < FRAMES ? picture : NULL, NULL);
            if (result < 0) {
                fprintf(stderr, "10-bit: encoder_encode failed on frame %d\n", frame);
                return 1;
            }
            for (uint32_t n = 0; n < nal_count; ++n) total_bytes += nals[n].sizeBytes;
        } while (frame == FRAMES && result > 0);
    }
    api->encoder_close(encoder);
    api->picture_free(picture);
    api->param_free(param);
    if (total_bytes <= 0) {
        fprintf(stderr, "10-bit: the encoder produced no bytes\n");
        return 1;
    }
    printf("x265 build %d: 8/10/12-bit interfaces present; 10-bit %d frames -> %ld bytes\n", X265_BUILD, FRAMES, total_bytes);
    return X265_BUILD == 224 ? 0 : 1;
}
