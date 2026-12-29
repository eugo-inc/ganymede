/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for x264: encode x264; calls x264_param_default_preset(), x264_param_apply_profile(), x264_encoder_open(), x264_picture_alloc().
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <x264.h>

#define WIDTH 320
#define HEIGHT 240
#define FRAMES 12

static int encode_at(int bit_depth) {
    x264_param_t param;
    if (x264_param_default_preset(&param, "medium", NULL) < 0) {
        fprintf(stderr, "%d-bit: x264_param_default_preset failed\n", bit_depth);
        return 1;
    }
    param.i_bitdepth = bit_depth;
    param.i_csp = X264_CSP_I420 | (bit_depth > 8 ? X264_CSP_HIGH_DEPTH : 0);
    param.i_width = WIDTH;
    param.i_height = HEIGHT;
    param.i_fps_num = 30;
    param.i_fps_den = 1;
    param.i_log_level = X264_LOG_ERROR;
    if (x264_param_apply_profile(&param, bit_depth > 8 ? "high10" : "high") < 0) {
        fprintf(stderr, "%d-bit: x264_param_apply_profile failed\n", bit_depth);
        return 1;
    }
    x264_t *encoder = x264_encoder_open(&param);
    if (encoder == NULL) {
        fprintf(stderr, "%d-bit: x264_encoder_open failed\n", bit_depth);
        return 1;
    }
    x264_picture_t picture, out_picture;
    if (x264_picture_alloc(&picture, param.i_csp, WIDTH, HEIGHT) < 0) {
        fprintf(stderr, "%d-bit: x264_picture_alloc failed\n", bit_depth);
        x264_encoder_close(encoder);
        return 1;
    }
    long total_bytes = 0;
    x264_nal_t *nals;
    int nal_count;
    for (int frame = 0; frame < FRAMES; ++frame) {
        for (int plane = 0; plane < 3; ++plane) {
            int plane_width = plane ? WIDTH / 2 : WIDTH, plane_height = plane ? HEIGHT / 2 : HEIGHT;
            for (int y = 0; y < plane_height; ++y) {
                for (int x = 0; x < plane_width; ++x) {
                    int value = plane ? 128 : (x + y + 3 * frame) & 0xFF;
                    if (bit_depth > 8) {
                        ((uint16_t *)(picture.img.plane[plane] + y * picture.img.i_stride[plane]))[x] = (uint16_t)(value << 2);
                    } else {
                        picture.img.plane[plane][y * picture.img.i_stride[plane] + x] = (uint8_t)value;
                    }
                }
            }
        }
        picture.i_pts = frame;
        int frame_size = x264_encoder_encode(encoder, &nals, &nal_count, &picture, &out_picture);
        if (frame_size < 0) {
            fprintf(stderr, "%d-bit: x264_encoder_encode failed on frame %d\n", bit_depth, frame);
            return 1;
        }
        total_bytes += frame_size;
    }
    while (x264_encoder_delayed_frames(encoder)) {
        int frame_size = x264_encoder_encode(encoder, &nals, &nal_count, NULL, &out_picture);
        if (frame_size < 0) {
            fprintf(stderr, "%d-bit: flushing failed\n", bit_depth);
            return 1;
        }
        total_bytes += frame_size;
    }
    x264_picture_clean(&picture);
    x264_encoder_close(encoder);
    if (total_bytes <= 0) {
        fprintf(stderr, "%d-bit: the encoder produced no bytes\n", bit_depth);
        return 1;
    }
    printf("x264 build %d, %d-bit: %d frames -> %ld bytes\n", X264_BUILD, bit_depth, FRAMES, total_bytes);
    return 0;
}

int main(void) {
    if (X264_BUILD != 165) {
        fprintf(stderr, "x264.h says build %d, the spec expects 165\n", X264_BUILD);
        return 1;
    }
    return encode_at(8) || encode_at(10);
}
