/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for xnnpack: batch matmul; calls xnn_create_batch_matrix_multiply_nc_f32(), xnn_reshape_batch_matrix_multiply_nc_f32(), aligned_alloc(), xnn_setup_batch_matrix_multiply_nc_f32().
 */

#include <xnnpack.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#define NOT_OPTIMISED __attribute__((noinline, optnone))
#define MAX_BATCH_AXES 3

NOT_OPTIMISED static void fill(float* data, size_t nitems, int step, int modulus) {
    for (size_t i = 0; i < nitems; i++) data[i] = (float)((int)(i * (size_t)step % (size_t)modulus) - modulus / 2);
}

/* The number of items of `out` that differ from the plain product of the two batches. */
NOT_OPTIMISED static int count_wrong(size_t axes, const size_t* batch_a, const size_t* batch_b, size_t m, size_t k,
                                     size_t n, const float* a, const float* b, const float* out, size_t batches) {
    int wrong = 0;
    for (size_t batch = 0; batch < batches; batch++) {
        size_t rest = batch, index_a = 0, index_b = 0, stride_a = 1, stride_b = 1;
        for (size_t d = axes; d-- > 0;) {
            size_t extent = batch_a[d] > batch_b[d] ? batch_a[d] : batch_b[d], position = rest % extent;
            rest /= extent;
            index_a += (batch_a[d] == 1 ? 0 : position) * stride_a;
            index_b += (batch_b[d] == 1 ? 0 : position) * stride_b;
            stride_a *= batch_a[d];
            stride_b *= batch_b[d];
        }
        for (size_t i = 0; i < m; i++) {
            for (size_t j = 0; j < n; j++) {
                float sum = 0.0f;
                for (size_t l = 0; l < k; l++) sum += a[(index_a * m + i) * k + l] * b[(index_b * k + l) * n + j];
                wrong += out[(batch * m + i) * n + j] != sum;
            }
        }
    }
    return wrong;
}

/* Multiplies one pair of batches: the number of wrong items, or -1 when XNNPACK refused a valid call. */
NOT_OPTIMISED static int check(size_t axes, const size_t* batch_a, const size_t* batch_b, size_t m, size_t k, size_t n) {
    size_t count_a = 1, count_b = 1, batches = 1, workspace_size = 0, workspace_alignment = 0;
    for (size_t d = 0; d < axes; d++) {
        count_a *= batch_a[d];
        count_b *= batch_b[d];
        batches *= batch_a[d] > batch_b[d] ? batch_a[d] : batch_b[d];
    }
    float* a = calloc(count_a * m * k * sizeof(float) + XNN_EXTRA_BYTES, 1);
    float* b = calloc(count_b * k * n * sizeof(float) + XNN_EXTRA_BYTES, 1);
    float* out = calloc(batches * m * n * sizeof(float) + XNN_EXTRA_BYTES, 1);
    if (a == NULL || b == NULL || out == NULL) return -1;
    fill(a, count_a * m * k, 7, 23);
    fill(b, count_b * k * n, 5, 19);

    xnn_operator_t op = NULL;
    void* workspace = NULL;
    int wrong = -1;
    enum xnn_status status = xnn_create_batch_matrix_multiply_nc_f32(/*flags=*/0, &op);
    if (status == xnn_status_success) {
        status = xnn_reshape_batch_matrix_multiply_nc_f32(op, axes, batch_a, batch_b, m, k, n, &workspace_size,
                                                          &workspace_alignment, /*threadpool=*/NULL);
    }
    /* aligned_alloc wants a size that is a multiple of the alignment, and more than 0. */
    if (status == xnn_status_success) workspace = aligned_alloc(128, (workspace_size / 128 + 1) * 128);
    if (status == xnn_status_success && workspace == NULL) return -1;
    if (status == xnn_status_success) status = xnn_setup_batch_matrix_multiply_nc_f32(op, workspace, a, b, out);
    if (status == xnn_status_success) status = xnn_run_operator(op, /*threadpool=*/NULL);
    if (status == xnn_status_success) wrong = count_wrong(axes, batch_a, batch_b, m, k, n, a, b, out, batches);
    if (status != xnn_status_success) fprintf(stderr, "XNNPACK answered status %d\n", (int)status);

    xnn_delete_operator(op);
    free(workspace);
    free(a);
    free(b);
    free(out);
    return wrong;
}

int main(void) {
    static const struct {
        size_t axes, a[MAX_BATCH_AXES], b[MAX_BATCH_AXES];
    } cases[] = {
        {1, {1}, {1}}, {1, {2}, {2}}, {2, {2, 3}, {2, 3}}, {2, {2, 3}, {1, 3}}, {2, {4, 1}, {4, 5}}, {3, {2, 1, 4}, {2, 3, 1}},
    };
    if (xnn_initialize(/*allocator=*/NULL) != xnn_status_success) return 2;
    int bad = 0;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        int wrong = check(cases[i].axes, cases[i].a, cases[i].b, /*m=*/3, /*k=*/5, /*n=*/4);
        printf("case %zu, %zu batch axes: %d wrong (-1: refused)\n", i, cases[i].axes, wrong);
        if (wrong != 0) bad = 1;
    }
    xnn_deinitialize();
    if (bad) {
        fprintf(stderr, "XNNPACK's batch matrix multiply refused or got wrong a valid batch\n");
        return 1;
    }
    printf("xnnpack batch matmul test OK\n");
    return 0;
}
