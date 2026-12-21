/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for lame: nan refusal; calls lame_init(), lame_set_in_samplerate(), lame_set_num_channels(), lame_set_brate().
 */

#define _GNU_SOURCE
#include <lame/lame.h>

#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SAMPLE_COUNT 4608 /* four frames of 1152 */
#define BAD_INPUT_DATA (-14) /* LAME_BADINPUTDATA in lame.h's lame_errorcodes_t */

static float float_from_bits(uint32_t bits) {
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static uint32_t bits_of_float(float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    return bits;
}

/* A stereo 44.1 kHz encoder at 128 kbit/s, ready for samples; NULL on failure. */
static lame_global_flags *open_encoder(void) {
    lame_global_flags *flags = lame_init();
    if (flags == NULL) {
        fprintf(stderr, "lame_init returned NULL\n");
        return NULL;
    }
    lame_set_in_samplerate(flags, 44100);
    lame_set_num_channels(flags, 2);
    lame_set_brate(flags, 128);
    if (lame_init_params(flags) < 0) {
        fprintf(stderr, "lame_init_params failed\n");
        lame_close(flags);
        return NULL;
    }
    return flags;
}

int main(void) {
    static float left[SAMPLE_COUNT];
    static float right[SAMPLE_COUNT];
    static unsigned char mp3[SAMPLE_COUNT + SAMPLE_COUNT / 4 + 7200]; /* 1.25 * n + 7200: lame.h's worst case */
    const float not_a_number = float_from_bits(0x7fc00000u);

    Dl_info library_info;
    if (dladdr((void *)&lame_init, &library_info) != 0 && library_info.dli_fname != NULL) {
        printf("libmp3lame loaded from: %s\n", library_info.dli_fname);
    } else {
        printf("libmp3lame loaded from: (dladdr could not say)\n");
    }

    int failures = 0;

    /* 1. lame_set_scale refuses NaN and keeps the value it had. */
    lame_global_flags *flags = lame_init();
    if (flags == NULL) {
        fprintf(stderr, "lame_init returned NULL\n");
        return 1;
    }
    if (lame_set_scale(flags, 0.5f) != 0) {
        fprintf(stderr, "lame_set_scale(0.5) was refused; the control value must be accepted\n");
        lame_close(flags);
        return 1;
    }
    const int scale_rc = lame_set_scale(flags, not_a_number);
    const float scale_after = lame_get_scale(flags);
    lame_close(flags);
    if (scale_rc != -1) {
        fprintf(stderr, "1. FAIL: lame_set_scale(NaN) returned %d, want -1: the library's NaN screen is gone\n", scale_rc);
        ++failures;
    } else if (bits_of_float(scale_after) != bits_of_float(0.5f)) {
        fprintf(stderr, "1. FAIL: lame_get_scale after a refused NaN is 0x%08x, want 0.5 (0x%08x): the NaN was stored\n",
                (unsigned)bits_of_float(scale_after), (unsigned)bits_of_float(0.5f));
        ++failures;
    } else {
        printf("1. lame_set_scale(NaN) = -1, scale stays 0.5\n");
    }

    /* 3 before 2, so a failing control is reported as such: a quiet ramp at a quarter of full scale (+/- 32768). */
    for (int i = 0; i < SAMPLE_COUNT; ++i) {
        left[i] = 8192.0f * (float)((i % 200) - 100) / 100.0f;
        right[i] = left[i];
    }
    flags = open_encoder();
    if (flags == NULL) {
        return 1;
    }
    const int finite_rc = lame_encode_buffer_float(flags, left, right, SAMPLE_COUNT, mp3, (int)sizeof mp3);
    const int flushed = finite_rc < 0 ? -1 : lame_encode_flush(flags, mp3 + finite_rc, (int)sizeof mp3 - finite_rc);
    lame_close(flags);
    if (finite_rc < 0 || flushed < 0 || finite_rc + flushed <= 0) {
        fprintf(stderr, "3. FAIL: the finite control: lame_encode_buffer_float returned %d, the flush %d\n", finite_rc,
                flushed);
        ++failures;
    } else {
        printf("3. control: lame_encode_buffer_float(finite) = %d, %d MP3 bytes with the flush\n", finite_rc,
               finite_rc + flushed);
    }

    /* 2. lame_encode_buffer_float refuses a NaN sample. */
    left[SAMPLE_COUNT - 1] = not_a_number;
    flags = open_encoder();
    if (flags == NULL) {
        return 1;
    }
    const int nan_rc = lame_encode_buffer_float(flags, left, right, SAMPLE_COUNT, mp3, (int)sizeof mp3);
    lame_close(flags);
    if (nan_rc != BAD_INPUT_DATA) {
        fprintf(stderr, "2. FAIL: lame_encode_buffer_float with a NaN sample returned %d, want %d (LAME_BADINPUTDATA): "
                        "the library's NaN screen is gone\n",
                nan_rc, BAD_INPUT_DATA);
        ++failures;
    } else {
        printf("2. lame_encode_buffer_float(NaN at the last sample) = %d\n", nan_rc);
    }

    if (failures != 0) {
        fprintf(stderr, "LAME-NAN-REFUSAL: FAIL (%d of 3 aspects)\n", failures);
        return 1;
    }
    printf("LAME-NAN-REFUSAL: PASS\n");
    return 0;
}
