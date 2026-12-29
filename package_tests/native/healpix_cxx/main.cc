/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for healpix_cxx: core API; calls pointing(), back(), wave(), xcomplex().
 */

#include <alm.h>
#include <alm_healpix_tools.h>
#include <arr.h>
#include <healpix_base.h>
#include <healpix_map.h>
#include <pointing.h>
#include <xcomplex.h>

#include <cmath>
#include <cstdio>

int main() {
  Healpix_Base base(32, RING, SET_NSIDE);
  if (base.Npix() != 12288 || base.ang2pix(pointing(0., 0.)) != 0) return 1;
  for (int i = 0; i < base.Npix(); i += 97)
    if (base.nest2ring(base.ring2nest(i)) != i) return 2;
  Alm<xcomplex<double>> wave(20, 20), back(20, 20);
  wave.SetToZero();
  wave(5, 3) = xcomplex<double>(2., -1.);
  Healpix_Map<double> map(32, RING, SET_NSIDE);
  alm2map(wave, map);
  arr<double> weight(64);
  weight.fill(1.);
  map2alm_iter(map, back, 3, weight);
  if (std::abs(back(5, 3) - wave(5, 3)) > 1e-6 || std::abs(back(6, 3)) > 1e-6) return 3;
  std::printf("OK\n");
  return 0;
}
