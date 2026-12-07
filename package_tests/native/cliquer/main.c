/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for cliquer: core API; calls graph_new(), clique_unweighted_max_weight(), clique_unweighted_find_single(), set_size().
 */

#include <cliquer/cliquer.h>
#include <stdio.h>

int main(void) {
  static const int edges[8][2] = {{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}, {4, 0}, {4, 1}};
  graph_t *g = graph_new(5);
  if (g == NULL) {
    fprintf(stderr, "graph_new failed\n");
    return 1;
  }
  for (int i = 0; i < 8; ++i) {
    GRAPH_ADD_EDGE(g, edges[i][0], edges[i][1]);
  }
  clique_options options = *clique_default_options;
  options.time_function = NULL;  // no progress output
  int size = clique_unweighted_max_weight(g, &options);
  set_t clique = clique_unweighted_find_single(g, 0, 0, FALSE, &options);
  if (size != 4 || clique == NULL || set_size(clique) != 4) {
    fprintf(stderr, "largest clique: size %d, set %s\n", size, clique == NULL ? "none" : "found");
    return 1;
  }
  for (int v = 0; v < 4; ++v) {
    if (!SET_CONTAINS(clique, v)) {
      fprintf(stderr, "vertex %d is not in the clique found\n", v);
      return 1;
    }
  }
  set_free(clique);
  graph_free(g);
  printf("OK\n");
  return 0;
}
