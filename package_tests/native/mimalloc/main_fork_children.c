/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for mimalloc: fork children; calls atomic_load(), atomic_store(), mi_is_in_heap_region(), mi_version().
 */

#include <mimalloc.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { PARENT_THREADS = 8, CHILD_THREADS = 4, CHILDREN = 200, SLOTS = 64, CHILD_LIMIT_S = 15 };

static atomic_bool stop;

/* Replaces blocks of 1 to 3,000 bytes, and now and then one of up to 200,000, in a small table. */
static void churn(unsigned *state, int steps) {
    char *blocks[SLOTS] = {NULL};
    for (int i = 0; i < steps; i++) {
        *state ^= *state << 13U;
        *state ^= *state >> 17U;
        *state ^= *state << 5U;
        const unsigned slot = *state % SLOTS;
        const size_t limit = (*state & 0x40000000U) != 0U ? 200000U : 3000U;
        free(blocks[slot]);
        blocks[slot] = malloc((*state >> 8U) % limit + 1U);
        if (blocks[slot] != NULL) {
            *(volatile char *)blocks[slot] = 1;
        }
    }
    for (int i = 0; i < SLOTS; i++) {
        free(blocks[i]);
    }
}

static void *allocates_all_the_time(void *seed) {
    unsigned state = *(const unsigned *)seed;
    while (!atomic_load(&stop)) {
        churn(&state, 1000);
    }
    return NULL;
}

static void *allocates_once(void *seed) {
    (void)seed;
    unsigned state = 77U;
    churn(&state, 8);
    return NULL;
}

static void *starts_short_threads(void *seed) {
    while (!atomic_load(&stop)) {
        pthread_t thread;
        if (pthread_create(&thread, NULL, allocates_once, seed) == 0) {
            pthread_join(thread, NULL);
        }
    }
    return NULL;
}

static _Noreturn void child(void) {
    unsigned state = 5U;
    churn(&state, 20000);
    pthread_t threads[CHILD_THREADS];
    for (int i = 0; i < CHILD_THREADS; i++) {
        if (pthread_create(&threads[i], NULL, allocates_once, NULL) != 0) {
            _exit(3);
        }
    }
    for (int i = 0; i < CHILD_THREADS; i++) {
        pthread_join(threads[i], NULL);
    }
    _exit(0);
}

/* 0 when the child ended well; anything else is said on stderr. */
static int wait_for(pid_t pid, int number, const char *kind) {
    const struct timespec pause = {0, 2000000};
    for (int waited_ms = 0; waited_ms < CHILD_LIMIT_S * 1000; waited_ms += 2) {
        int status = 0;
        const pid_t done = waitpid(pid, &status, WNOHANG);
        if (done == pid) {
            if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
                return 0;
            }
            fprintf(stderr, "mimalloc fork test FAILED: child %d ended with status %d (parent %s)\n", number, status, kind);
            return 1;
        }
        nanosleep(&pause, NULL);
    }
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
    fprintf(stderr, "mimalloc fork test FAILED: child %d hung for %d s (parent %s)\n", number, CHILD_LIMIT_S, kind);
    return 1;
}

static int run(void *(*work)(void *), const char *kind) {
    unsigned seeds[PARENT_THREADS];
    pthread_t threads[PARENT_THREADS];
    int failed = 0;
    atomic_store(&stop, false);
    for (unsigned i = 0; i < PARENT_THREADS; i++) {
        seeds[i] = i * 7919U + 1U;
        if (pthread_create(&threads[i], NULL, work, &seeds[i]) != 0) {
            fprintf(stderr, "mimalloc fork test FAILED: pthread_create\n");
            return 1;
        }
    }
    for (int number = 1; number <= CHILDREN && failed == 0; number++) {
        const pid_t pid = fork();
        if (pid == 0) {
            child();
        }
        if (pid < 0) {
            fprintf(stderr, "mimalloc fork test FAILED: fork\n");
            failed = 1;
        } else {
            failed = wait_for(pid, number, kind);
        }
    }
    atomic_store(&stop, true);
    for (int i = 0; i < PARENT_THREADS; i++) {
        pthread_join(threads[i], NULL);
    }
    return failed;
}

int main(void) {
    void *probe = malloc(32);
    if (!mi_is_in_heap_region(probe)) {
        fprintf(stderr, "mimalloc fork test FAILED: malloc is not mimalloc's, so this run would prove nothing\n");
        return 1;
    }
    free(probe);
    if (run(allocates_all_the_time, "allocates all the time") != 0 || run(starts_short_threads, "keeps starting threads") != 0) {
        return 1;
    }
    printf("OK mimalloc %d: 2 x %d children of a busy parent all ended\n", mi_version(), CHILDREN);
    return 0;
}
