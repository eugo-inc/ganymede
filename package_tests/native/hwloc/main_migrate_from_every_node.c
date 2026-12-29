/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for hwloc: migrate from every node; calls hwloc_bitmap_alloc(), hwloc_topology_init(), hwloc_topology_set_synthetic(), hwloc_topology_set_flags().
 */

#include <errno.h>
#include <hwloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <sys/syscall.h>

enum { NODES = 8 };
static int asked;
static unsigned long from_nodes, to_nodes, highest;

long syscall(long number, ...)
{
    va_list arguments;

    if (SYS_migrate_pages == number) {
        va_start(arguments, number);
        (void) va_arg(arguments, int); /* the process: 0, this one */
        highest = va_arg(arguments, unsigned long);
        from_nodes = *va_arg(arguments, const unsigned long *);
        to_nodes = *va_arg(arguments, const unsigned long *);
        va_end(arguments);
        asked++;
        return 0;
    }
    if (SYS_set_mempolicy == number) {
        return 0;
    }
    errno = ENOSYS; /* what hwloc asks besides is a question it can do without */
    return -1;
}

int main(void)
{
    const unsigned long every_node = (1UL << NODES) - 1;
    hwloc_topology_t topology;
    hwloc_nodeset_t wanted = hwloc_bitmap_alloc();
    int result;

    if (hwloc_topology_init(&topology) || hwloc_topology_set_synthetic(topology, "node:8 core:1 pu:1")
        || hwloc_topology_set_flags(topology, HWLOC_TOPOLOGY_FLAG_IS_THISSYSTEM) || hwloc_topology_load(topology)) {
        fprintf(stderr, "cannot build the picture of a machine with %d memory nodes\n", NODES);
        return 1;
    }
    hwloc_bitmap_only(wanted, 5);
    result = hwloc_set_membind(topology, wanted, HWLOC_MEMBIND_BIND,
                               HWLOC_MEMBIND_THREAD | HWLOC_MEMBIND_BYNODESET | HWLOC_MEMBIND_MIGRATE);
    printf("result=%d asked=%d nodes_named=%lu from=0x%lx to=0x%lx\n", result, asked, highest, from_nodes, to_nodes);
    if (0 != result || 1 != asked || highest < NODES || 1UL << 5 != to_nodes) {
        fprintf(stderr, "hwloc did not ask to move the pages to node 5\n");
        return 1;
    }
    if (every_node != (from_nodes & every_node)) {
        fprintf(stderr, "pages on nodes missing from 0x%lx stay where they are\n", from_nodes);
        return 1;
    }
    hwloc_bitmap_free(wanted);
    hwloc_topology_destroy(topology);
    return 0;
}
