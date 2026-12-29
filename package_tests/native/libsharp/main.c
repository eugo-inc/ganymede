/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for libsharp: core API; calls sharp_make_gauss_geom_info(), sharp_make_triangular_alm_info(), sharp_alm_index(), sharp_execute().
 */

#include <complex.h>
#include <libsharp/sharp.h>
#include <libsharp/sharp_almhelpers.h>
#include <libsharp/sharp_geomhelpers.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

int main(void) {
  const int lmax = 15, rings = 16, points = 32;
  sharp_geom_info *grid;
  sharp_alm_info *waves;
  sharp_make_gauss_geom_info(rings, points, 0., 1, points, &grid);
  sharp_make_triangular_alm_info(lmax, lmax, 1, &waves);
  ptrdiff_t count = ((lmax + 1) * (lmax + 2)) / 2, at = sharp_alm_index(waves, 3, 2);
  double _Complex *in = calloc(count, sizeof(*in)), *out = calloc(count, sizeof(*out));
  double *map = calloc(rings * points, sizeof(double)), worst = 0;
  in[at] = 1.5 - 0.5 * I;
  sharp_execute(SHARP_ALM2MAP, 0, &in, &map, grid, waves, SHARP_DP, NULL, NULL);
  sharp_execute(SHARP_MAP2ALM, 0, &out, &map, grid, waves, SHARP_DP | SHARP_ADD, NULL, NULL);
  for (ptrdiff_t i = 0; i < count; i++) worst = fmax(worst, cabs(in[i] - out[i]));
  if (!(worst < 1e-12)) {
    fprintf(stderr, "wrong by %g\n", worst);
    return 1;
  }
  sharp_destroy_geom_info(grid);
  sharp_destroy_alm_info(waves);
  free(in); free(out); free(map);
  printf("OK\n");
  return 0;
}
