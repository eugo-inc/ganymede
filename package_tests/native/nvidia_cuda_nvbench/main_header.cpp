/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for nvidia_cuda_nvbench: header; compiles against <nvbench/version.cuh>, <nvbench/git_revision.cuh>.
 */

#include <cstdio>
#include <cstring>
#include <nvbench/version.cuh>
#include <nvbench/git_revision.cuh>

int main() {
    if (NVBENCH_VERSION_MAJOR != 0 || NVBENCH_VERSION_MINOR != 1) {
        std::fprintf(stderr, "unexpected NVBench version %d.%d\n", NVBENCH_VERSION_MAJOR, NVBENCH_VERSION_MINOR);
        return 1;
    }
    if (std::strncmp(NVBENCH_GIT_SHA1, "ee1dbedefbf892a63244b9fa17b5c06d61188d96", 40) != 0) {
        std::fprintf(stderr, "unexpected NVBench commit %s\n", NVBENCH_GIT_SHA1);
        return 1;
    }
    std::printf("cuda_nvbench headers OK: NVBench %d.%d.%d at %s\n", NVBENCH_VERSION_MAJOR, NVBENCH_VERSION_MINOR,
                NVBENCH_VERSION_PATCH, NVBENCH_GIT_SHA1);
    return 0;
}
