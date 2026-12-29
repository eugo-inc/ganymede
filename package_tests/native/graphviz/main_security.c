/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for graphviz: security; calls ND_coord(), agnode(), agmemread(), gvLayout().
 */

#include <graphviz/cgraph.h>
#include <graphviz/gvc.h>

#include <stdio.h>

typedef struct {
    const char *report;
    const char *source;
    const char *same_rank[2]; /* two nodes that must stand on one rank, or NULL: only the layout itself is checked */
    const char *below;        /* a node that must stand under them, or NULL */
} Case;

static const Case kCases[] = {
    {"CVE-2025-71484", "digraph { {rank=min; a; b} {rank=max; b; c} b -> d -> e }", {"a", "c"}, "d"},
    {"CVE-2025-71484", "digraph { {rank=max; b; c} {rank=min; a; b} b -> d -> e }", {"a", "c"}, "d"},
    {"CVE-2025-71484", "digraph { {rank=source; b} {rank=sink; b} b -> d -> e }", {"b", "b"}, "d"},
    {"CVE-2025-71484", "digraph{{rank=min 00}{rank=max 00}->1->0}", {NULL, NULL}, NULL},
    {"CVE-2025-71493",
     "digraph { subgraph cluster_a { a -> b } subgraph cluster_b { x -> y -> z } { rank=same; b; z } }",
     {"b", "z"},
     NULL},
    {"CVE-2025-71493",
     "digraph { subgraph cluster_a { a; b -> c } subgraph cluster_b { x -> y -> z } { rank=same; b; x } }",
     {"b", "x"},
     NULL},
    {"CVE-2025-71493",
     "digraph {l\"\"\"\"[l=\"\"t=e t=e]\"\"[l=\"\"t=e t=e]\"\"{subgraph cluster{00\"\"{c->2[]}{A[n=2]}Act_23->4->5}}"
     "{subgraph cluster{\"\"{1->0[minlen=2]}}}{Act_23 00[n=2]rank=same}}",
     {NULL, NULL},
     NULL},
    {"CVE-2025-71489", "digraph{nslimit1=0subgraph{subgraph cluster{a1->00}0->a1}->0}", {NULL, NULL}, NULL},
    {"issue 2901", "digraph{concentrate=true; {rank=same; a; b} b -> a:e; a -> b:e}", {"a", "b"}, NULL},
};

static int fail(const Case *c, const char *what) {
    fprintf(stderr, "GRAPHVIZ-SECURITY-CHECK: FAIL: %s: %s: %s\n", c->report, what, c->source);
    return 1;
}

static double height_of(Agraph_t *graph, const char *name) {
    return ND_coord(agnode(graph, (char *)name, 0)).y;
}

static int check(GVC_t *gvc, const Case *c) {
    Agraph_t *graph = agmemread(c->source);
    if (graph == NULL) {
        return fail(c, "the graph cannot be read");
    }
    if (gvLayout(gvc, graph, "dot") != 0) {
        return fail(c, "the layout fails");
    }
    int failed = 0;
    if (c->same_rank[0] != NULL) {
        double first = height_of(graph, c->same_rank[0]);
        if (first != height_of(graph, c->same_rank[1])) {
            failed = fail(c, "nodes of one rank stand on two");
        } else if (c->below != NULL && !(height_of(graph, c->below) < first)) {
            failed = fail(c, "the first rank is not on top");
        }
    }
    gvFreeLayout(gvc, graph);
    agclose(graph);
    return failed;
}

int main(void) {
    GVC_t *gvc = gvContext();
    if (gvc == NULL) {
        fprintf(stderr, "GRAPHVIZ-SECURITY-CHECK: FAIL: no Graphviz context\n");
        return 1;
    }
    int failures = 0;
    for (size_t i = 0; i < sizeof kCases / sizeof kCases[0]; i++) {
        failures += check(gvc, &kCases[i]);
    }
    gvFreeContext(gvc);
    if (failures != 0) {
        return 1;
    }
    printf("GRAPHVIZ-SECURITY-CHECK: PASS: %zu crafted graphs are laid out as they should\n", sizeof kCases / sizeof kCases[0]);
    return 0;
}
