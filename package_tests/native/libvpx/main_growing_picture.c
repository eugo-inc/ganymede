/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for libvpx: growing picture; calls vpx_codec_enc_config_default(), vpx_codec_vp9_cx(), vpx_codec_enc_init(), vpx_codec_error().
 */

#include <stdio.h>
#include <vpx/vp8cx.h>
#include <vpx/vpx_encoder.h>

enum { kFirstWidth = 320, kFirstHeight = 180, kSizes = 3, kFramesPerSize = 12 };

static void draw(vpx_image_t *image, unsigned frame) {
    unsigned noise = frame * 7919u + 1u;
    for (int plane = 0; plane < 3; ++plane) {
        const unsigned width = plane ? (image->d_w + 1) / 2 : image->d_w;
        const unsigned height = plane ? (image->d_h + 1) / 2 : image->d_h;
        for (unsigned y = 0; y < height; ++y) {
            for (unsigned x = 0; x < width; ++x) {
                noise = noise * 1103515245u + 12345u;
                image->planes[plane][(size_t)y * (size_t)image->stride[plane] + x] =
                    (unsigned char)(100u + ((x + y + 2u * frame) & 63u) + ((noise >> 16) & 15u));
            }
        }
    }
}

int main(void) {
    vpx_codec_ctx_t codec;
    vpx_codec_enc_cfg_t config;
    if (vpx_codec_enc_config_default(vpx_codec_vp9_cx(), &config, 0) != VPX_CODEC_OK) {
        return 1;
    }
    config.g_w = kFirstWidth;
    config.g_h = kFirstHeight;
    config.g_pass = VPX_RC_ONE_PASS;
    config.g_lag_in_frames = 0;
    config.rc_end_usage = VPX_CBR;
    config.rc_target_bitrate = 400;
    if (vpx_codec_enc_init(&codec, vpx_codec_vp9_cx(), &config, 0) != VPX_CODEC_OK) {
        fprintf(stderr, "LIBVPX-GROWING-PICTURE: FAIL: the encoder does not start: %s\n", vpx_codec_error(&codec));
        return 2;
    }
    vpx_codec_control(&codec, VP8E_SET_CPUUSED, 7);
    vpx_codec_control(&codec, VP9E_SET_NOISE_SENSITIVITY, 1);

    unsigned frame = 0;
    for (int size = 0; size < kSizes; ++size) {
        config.g_w = (unsigned)kFirstWidth << size;
        config.g_h = (unsigned)kFirstHeight << size;
        vpx_image_t *image = vpx_img_alloc(NULL, VPX_IMG_FMT_I420, config.g_w, config.g_h, 16);
        if (image == NULL || vpx_codec_enc_config_set(&codec, &config) != VPX_CODEC_OK) {
            fprintf(stderr, "LIBVPX-GROWING-PICTURE: FAIL: %ux%u is refused: %s\n", config.g_w, config.g_h, vpx_codec_error(&codec));
            return 3;
        }
        for (int i = 0; i < kFramesPerSize; ++i, ++frame) {
            draw(image, frame);
            if (vpx_codec_encode(&codec, image, frame, 1, 0, VPX_DL_REALTIME) != VPX_CODEC_OK) {
                fprintf(stderr, "LIBVPX-GROWING-PICTURE: FAIL: picture %u at %ux%u: %s\n", frame, config.g_w, config.g_h,
                        vpx_codec_error(&codec));
                return 4;
            }
            for (vpx_codec_iter_t packet = NULL; vpx_codec_get_cx_data(&codec, &packet) != NULL;) {
            }
        }
        vpx_img_free(image);
    }
    vpx_codec_destroy(&codec);
    printf("LIBVPX-GROWING-PICTURE: PASS: %u pictures in %d sizes, with noise reduction\n", frame, kSizes);
    return 0;
}
