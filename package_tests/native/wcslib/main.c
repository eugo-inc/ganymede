/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for wcslib: core API; calls wcsini(), wcsset(), wcsp2s(), wcss2p().
 */

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wcs.h>
#include <wcslib.h>

int main(void) {
  struct wcsprm picture;
  picture.flag = -1;
  if (wcsini(1, 2, &picture)) return 1;
  strcpy(picture.ctype[0], "RA---TAN");
  strcpy(picture.ctype[1], "DEC--TAN");
  picture.crpix[0] = picture.crpix[1] = 50.;
  picture.crval[0] = 45.;
  picture.crval[1] = 30.;
  picture.cdelt[0] = -0.1;
  picture.cdelt[1] = 0.1;
  if (wcsset(&picture)) return 2;
  double pixel[4] = {50., 50., 71., 38.}, world[4], back[4], phi[2], theta[2], image[4];
  int stat[2];
  if (wcsp2s(&picture, 2, 2, pixel, image, phi, theta, world, stat)) return 3;
  if (fabs(world[0] - 45.) > 1e-12 || fabs(world[1] - 30.) > 1e-12) return 4;
  if (!(world[2] < 45. && world[3] < 30.)) return 5;
  if (wcss2p(&picture, 2, 2, world, phi, theta, image, back, stat)) return 6;
  for (int i = 0; i < 4; i++)
    if (fabs(back[i] - pixel[i]) > 1e-9) return 7;
  wcsfree(&picture);
  int version[3];
  printf("WCSLIB %s\nOK\n", wcslib_version(version));
  return 0;
}
