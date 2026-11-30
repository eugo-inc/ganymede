/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for asmjit: core API; calls function().
 */

#include <asmjit/a64.h>
#include <asmjit/x86.h>

#include <cstdio>

using namespace asmjit;

typedef int (*ReturnFortyTwo)(void);

int main() {
    JitRuntime runtime;
    CodeHolder code;
    code.init(runtime.environment(), runtime.cpuFeatures());
    a64::Assembler assembler(&code);
    assembler.mov(a64::w0, 42);
    assembler.ret(a64::x30);
    ReturnFortyTwo function = nullptr;
    Error error = runtime.add(&function, &code);
    if (error != kErrorOk || function == nullptr) {
        std::printf("FAIL: JitRuntime::add returned %u\n", unsigned(error));
        return 1;
    }
    const int value = function();
    runtime.release(function);
    if (value != 42) {
        std::printf("FAIL: the generated AArch64 function returned %d, expected 42\n", value);
        return 1;
    }

    Environment x64_environment(Arch::kX64);
    CodeHolder x64_code;
    if (x64_code.init(x64_environment) != kErrorOk) {
        std::printf("FAIL: no x86-64 code holder (the x86-64 generator is missing)\n");
        return 1;
    }
    x86::Assembler x64_assembler(&x64_code);
    x64_assembler.mov(x86::eax, 42);
    x64_assembler.ret();
    if (x64_code.codeSize() != 6) {  // B8 2A 00 00 00 (mov eax, 42) + C3 (ret)
        std::printf("FAIL: x86-64 code is %zu bytes, expected 6\n", x64_code.codeSize());
        return 1;
    }
    std::printf("OK: AArch64 JIT returned 42; x86-64 assembler wrote 6 bytes\n");
    return 0;
}
