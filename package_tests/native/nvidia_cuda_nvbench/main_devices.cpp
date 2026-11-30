/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for nvidia_cuda_nvbench: devices; calls nvbench::device_manager::get().
 */

#include <cstdio>
#include <nvbench/device_manager.cuh>

int main() {
    auto &manager = nvbench::device_manager::get();
    const int count = manager.get_number_of_devices();
    if (count < 1) {
        std::fprintf(stderr, "NVBench found no GPU\n");
        return 1;
    }
    const auto &device = manager.get_device(0);
    std::printf("cuda_nvbench devices OK: %d GPU(s); GPU 0 is %s, sm_%d\n", count, device.get_name().data(),
                device.get_sm_version() / 10);
    return 0;
}
