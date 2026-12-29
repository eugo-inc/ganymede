/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for ng_log: core API; calls nglog::IsLoggingInitialized(), nglog::InitializeLogging(), nglog::ShutdownLogging().
 */

#include <ng-log/logging.h>
#include <cassert>
#include <cstdio>

int main(int argc, char *argv[]) {
    /* Quiet ng-log: send to stderr only, suppress INFO from stderr so the test output stays clean. */
    FLAGS_logtostderr = true;
    FLAGS_minloglevel = NGLOG_WARNING;

    assert(!nglog::IsLoggingInitialized());
    nglog::InitializeLogging(argv[0]);
    assert(nglog::IsLoggingInitialized());

    /* Exercise the core LOG macro — links + dispatches through the sink machinery. */
    LOG(INFO) << "demo-ng-log-smoke INFO line (suppressed by minloglevel)";
    LOG(WARNING) << "demo-ng-log-smoke WARNING line";

    nglog::ShutdownLogging();
    assert(!nglog::IsLoggingInitialized());

    std::printf("ng-log test OK\n");
    return 0;
}
