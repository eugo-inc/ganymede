/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for lerc: lerc1 negative offset; calls lerc_decode().
 */

#include <Lerc_c_api.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static unsigned char blob[128];
static unsigned int length;

static void add(const void *bytes, unsigned int count) {
  memcpy(blob + length, bytes, count);
  length += count;
}

static void add_int(int32_t value) { add(&value, 4); }
static void add_float(float value) { add(&value, 4); }

static int decodes_to(int value) {
  double largest_error = 0.5;
  unsigned char tile[2] = {0x83 /* one constant, held in one byte */, (unsigned char)value};
  float out[16];

  length = 0;
  add("CntZImage ", 10);
  add_int(11); /* version */
  add_int(8);  /* type */
  add_int(4);  /* rows */
  add_int(4);  /* columns */
  add(&largest_error, 8);
  add_int(0); /* the mask: every value is valid */
  add_int(0);
  add_int(0);
  add_float(1.0f);
  add_int(1); /* the values: one tile of two bytes */
  add_int(1);
  add_int(2);
  add_float(127.0f);
  add(tile, 2);

  memset(out, 0, sizeof out);
  unsigned int status = lerc_decode(blob, length, 0, NULL, 1, 4, 4, 1, 6 /* float */, out);
  if (status != 0) {
    fprintf(stderr, "value %d: lerc_decode says %u\n", value, status);
    return 0;
  }
  for (int i = 0; i < 16; i++) {
    if (out[i] != (float)value) {
      fprintf(stderr, "value %d comes back as %g\n", value, (double)out[i]);
      return 0;
    }
  }
  return 1;
}

int main(void) {
  static const int values[] = {-5, -1, -128, 0, 7, 127};
  int failures = 0;
  for (unsigned int i = 0; i < sizeof values / sizeof values[0]; i++) failures += !decodes_to(values[i]);
  puts(failures ? "FAILED" : "OK: small negative minima come back");
  return failures ? 1 : 0;
}
