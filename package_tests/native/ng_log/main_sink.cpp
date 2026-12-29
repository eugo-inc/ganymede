/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for ng_log: sink; calls CountingSink(), nglog::InitializeLogging(), nglog::AddLogSink(), nglog::RemoveLogSink().
 */

#include <ng-log/logging.h>
#include <cassert>
#include <cstdio>

class CountingSink : public nglog::LogSink {
public:
    CountingSink() : count_(0) {}

    void send(nglog::LogSeverity severity,
              const char * /*full_filename*/,
              const char * /*base_filename*/,
              int /*line*/,
              const nglog::LogMessageTime & /*logmsgtime*/,
              const char * /*message*/,
              size_t /*message_len*/) override {
        ++count_;
        last_severity_ = severity;
    }

    int count() const { return count_; }
    nglog::LogSeverity last_severity() const { return last_severity_; }

private:
    int count_;
    nglog::LogSeverity last_severity_ = NGLOG_INFO;
};

int main(int argc, char *argv[]) {
    FLAGS_logtostderr = true;
    FLAGS_minloglevel = NGLOG_INFO;
    nglog::InitializeLogging(argv[0]);

    CountingSink sink;
    assert(sink.count() == 0);

    nglog::AddLogSink(&sink);

    LOG(INFO) << "demo-ng-log sink probe: INFO #1";
    LOG(WARNING) << "demo-ng-log sink probe: WARNING #2";
    LOG(ERROR) << "demo-ng-log sink probe: ERROR #3";

    assert(sink.count() == 3);
    assert(sink.last_severity() == NGLOG_ERROR);

    nglog::RemoveLogSink(&sink);

    /* After removal, the sink must stop receiving messages. */
    LOG(WARNING) << "demo-ng-log sink probe: post-removal (should NOT reach sink)";
    assert(sink.count() == 3);

    nglog::ShutdownLogging();
    std::printf("ng-log LogSink test OK\n");
    return 0;
}
