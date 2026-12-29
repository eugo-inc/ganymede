/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for libuv: fork exit; calls uv_loop_init(), uv_queue_work(), uv_run(), uv_loop_close().
 */

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <uv.h>

enum { CHILDREN = 5, LIMIT_S = 10 };
static int done;

static void work(uv_work_t *request) { *(int *)request->data = 42; }
static void after(uv_work_t *request, int status) { (void)request; done += status == 0; }

/* One job on a worker thread: 1 when it ran and gave its answer. */
static int one_job(void) {
    uv_loop_t loop;
    uv_work_t request;
    int answer = 0;
    done = 0;
    request.data = &answer;
    if (uv_loop_init(&loop) || uv_queue_work(&loop, &request, work, after)) return 0;
    uv_run(&loop, UV_RUN_DEFAULT);
    uv_loop_close(&loop);
    return done == 1 && answer == 42;
}

/* The state of a child that calls exit() at once, or after a job of its own; -1 when it did not end within its limit. */
static int child_ends(int has_job) {
    int status = 0;
    fflush(stdout);
    const pid_t child = fork();
    if (child == 0) exit(has_job && !one_job() ? 1 : 0);
    for (int k = 0; k < LIMIT_S * 500; ++k) {
        if (waitpid(child, &status, WNOHANG) == child) return status;
        nanosleep(&(struct timespec){0, 2000000}, NULL);
    }
    kill(child, SIGKILL);
    waitpid(child, NULL, 0);
    return -1;
}

int main(void) {
    static const char *const names[] = {"a child that does nothing", "a child with a job of its own"};
    int bad = 0;
    if (!one_job()) { printf("LIBUV-FORK-EXIT: FAIL (the parent's own job did not run)\n"); return 1; }
    for (int has_job = 0; has_job < 2; ++has_job) {
        int status = 0;
        for (int k = 0; k < CHILDREN && status == 0; ++k) status = child_ends(has_job);
        if (status == 0) printf("LIBUV-FORK-EXIT: PASS %s\n", names[has_job]);
        else if (status == -1) printf("LIBUV-FORK-EXIT: FAIL %s HANGS at its end\n", names[has_job]);
        else printf("LIBUV-FORK-EXIT: FAIL %s ends with signal %d, exit code %d\n", names[has_job], WTERMSIG(status), WEXITSTATUS(status));
        bad += status != 0;
    }
    fflush(stdout);
    return bad ? 1 : 0;
}
