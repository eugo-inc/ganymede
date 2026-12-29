/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for tbb: concurrent vector; compiles against <condition_variable>, <mutex>, <new>.
 */

#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <mutex>
#include <new>
#include <stdexcept>
#include <thread>

#include <oneapi/tbb/concurrent_vector.h>
#include <unistd.h>
#include <csignal>

namespace {

std::mutex gate_mutex;
std::condition_variable gate;
bool should_block = false;
bool has_entered = false;
bool is_released = false;
std::size_t largest_allowed = 0;  // 0 = no limit

template <typename T>
struct TestAllocator {
    using value_type = T;
    TestAllocator() = default;
    template <typename U>
    TestAllocator(const TestAllocator<U>&) {}
    T* allocate(std::size_t count) {
        {
            std::unique_lock<std::mutex> lock(gate_mutex);
            if (largest_allowed != 0 && count * sizeof(T) > largest_allowed) {
                throw std::bad_alloc();
            }
            if (should_block) {
                has_entered = true;
                gate.notify_all();
                gate.wait(lock, [] { return is_released; });
            }
        }
        return std::allocator<T>().allocate(count);
    }
    void deallocate(T* memory, std::size_t count) { std::allocator<T>().deallocate(memory, count); }
    template <typename U>
    bool operator==(const TestAllocator<U>&) const { return true; }
};

int check_at_while_growing() {
    oneapi::tbb::concurrent_vector<int, TestAllocator<int>> numbers;
    should_block = true;
    std::thread grower([&numbers] { numbers.grow_by(16); });
    {
        std::unique_lock<std::mutex> lock(gate_mutex);
        gate.wait(lock, [] { return has_entered; });
    }
    // The vector says 16 elements; the block of element 8 does not exist yet.
    bool is_refused = false;
    const int* reference = nullptr;
    try {
        reference = &numbers.at(8);
    } catch (const std::out_of_range&) {
        is_refused = true;
    }
    {
        std::lock_guard<std::mutex> lock(gate_mutex);
        is_released = true;
        should_block = false;
    }
    gate.notify_all();
    grower.join();
    if (!is_refused) {
        std::fprintf(stderr, "tbb: at(8) gave the address %p for an element that is not there yet, not std::out_of_range\n", static_cast<const void*>(reference));
        return 1;
    }
    for (int i = 0; i < 16; ++i) {
        numbers.at(static_cast<std::size_t>(i)) = i;  // all there now: at() must work
    }
    return numbers.at(15) == 15 ? 0 : 1;
}

void on_alarm(int) {
    static const char text[] = "tbb: grow_to_at_least(2147483649) never came back: it raised the size and created nothing\n";
    [[maybe_unused]] const ssize_t written = write(STDERR_FILENO, text, sizeof(text) - 1);
    _exit(1);
}

int check_large_growth() {
    int failures = 0;
    for (const std::size_t size : {std::size_t{0x80000001}, std::size_t{1} << 32, (std::size_t{1} << 32) + 1}) {
        largest_allowed = 0;
        oneapi::tbb::concurrent_vector<char, TestAllocator<char>> letters;
        letters.push_back('a');
        largest_allowed = std::size_t{1} << 20;  // the large blocks are refused, so a real attempt ends in bad_alloc
        bool is_attempted = false;
        alarm(5);
        try {
            letters.grow_to_at_least(size);
        } catch (const std::bad_alloc&) {
            is_attempted = true;
        }
        alarm(0);
        if (!is_attempted) {
            std::fprintf(stderr, "tbb: grow_to_at_least(%zu) said it was done and created nothing\n", size);
            ++failures;
        }
        largest_allowed = 0;
    }
    return failures;
}

}  // namespace

int main(int argc, char**) {
    std::signal(SIGALRM, on_alarm);
    const int at_failures = check_at_while_growing();
    if (argc > 1) {
        return at_failures;
    }
    const int failures = at_failures + check_large_growth();
    if (failures == 0) {
        std::printf("tbb: concurrent_vector::at refuses a missing block, and growth beyond 2 billion elements is attempted\n");
    }
    return failures == 0 ? 0 : 1;
}
