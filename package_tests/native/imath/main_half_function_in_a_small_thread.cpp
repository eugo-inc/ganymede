/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for imath: half function in a small thread; calls half(), pthread_attr_init(), pthread_attr_setstacksize().
 */

#include <Imath/half.h>
#include <Imath/halfFunction.h>

#include <cstdio>
#include <pthread.h>

namespace {

float square(float x) { return x * x; }
double cube(double x) { return x * x * x; }

float squared = 0;
double cubed = 0;

void* in_a_small_thread(void*) {
    halfFunction<float> f(square);
    squared = f(half(1.5f));
    halfFunction<double> g(cube);
    cubed = g(half(-2.0f));
    return nullptr;
}

} // namespace

int main() {
    if (sizeof(halfFunction<float>) > 1024 || sizeof(halfFunction<double>) > 1024) {
        std::fprintf(stderr, "IMATH-STACK-CHECK: FAIL: a halfFunction<float> takes %zu bytes, a halfFunction<double> %zu, so a local one can "
                             "crash a small thread (IMATH_ENABLE_LARGE_STACK)\n",
                     sizeof(halfFunction<float>), sizeof(halfFunction<double>));
        return 1;
    }
    pthread_attr_t attributes;
    pthread_t thread;
    if (pthread_attr_init(&attributes) != 0 || pthread_attr_setstacksize(&attributes, 256 * 1024) != 0 ||
        pthread_create(&thread, &attributes, in_a_small_thread, nullptr) != 0 || pthread_join(thread, nullptr) != 0) {
        std::fprintf(stderr, "IMATH-STACK-CHECK: FAIL: no thread with a stack of 256 KB\n");
        return 1;
    }
    if (squared != 2.25f || cubed != -8.0) {
        std::fprintf(stderr, "IMATH-STACK-CHECK: FAIL: 1.5 squared is %g, -2 cubed is %g\n", squared, cubed);
        return 1;
    }
    std::printf("IMATH-STACK-CHECK: OK: two tables made and read in a thread with 256 KB of stack\n");
    return 0;
}
