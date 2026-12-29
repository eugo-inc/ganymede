/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for erfa: core API; calls eraEra00(), eraDat(), eraVersion().
 */

#include <erfa.h>
#include <erfaextra.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

int main(void) {
  double seconds = 0;
  if (fabs(eraEra00(2400000.5, 54388.0) - 0.4022837240028158102) > 1e-12) return 1;
  if (eraDat(2020, 1, 1, 0.0, &seconds) < 0 || seconds != 37.0) return 2;
  if (strcmp(eraVersion(), "2.0.1") != 0) {
    fprintf(stderr, "version %s\n", eraVersion());
    return 3;
  }
  printf("OK\n");
  return 0;
}
