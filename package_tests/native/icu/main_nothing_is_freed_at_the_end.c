/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for icu: nothing is freed at the end; calls u_setMemoryFunctions(), u_errorName(), ucol_open(), ucol_strcoll().
 */

#include <unicode/uclean.h>
#include <unicode/ucol.h>
#include <unicode/ustring.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static volatile int taken = 0;
static volatile int exit_when_given_back = 0;

static void *U_CALLCONV take(const void *context, size_t size) {
    (void)context;
    taken++;
    return malloc(size);
}

static void *U_CALLCONV resize(const void *context, void *memory, size_t size) {
    (void)context;
    return realloc(memory, size);
}

static void U_CALLCONV give_back(const void *context, void *memory) {
    (void)context;
    if (exit_when_given_back == 1) {
        static const char kMessage[] = "ICU-END-CHECK: FAIL: ICU freed its memory by itself after main() had returned (--enable-auto-cleanup)\n";
        (void)!write(2, kMessage, sizeof(kMessage) - 1);
        _exit(1);
    }
    if (exit_when_given_back != 0) {
        _exit(exit_when_given_back);
    }
    free(memory);
}

static void main_has_returned(void) { exit_when_given_back = 1; }

static int fail(const char *what) {
    fprintf(stderr, "ICU-END-CHECK: FAIL: %s\n", what);
    return 1;
}

int main(void) {
    UErrorCode status = U_ZERO_ERROR;
    u_setMemoryFunctions(NULL, take, resize, give_back, &status);
    if (U_FAILURE(status)) {
        return fail(u_errorName(status));
    }

    UCollator *collator = ucol_open("sv", &status);
    if (U_FAILURE(status)) {
        return fail(u_errorName(status));
    }
    static const UChar kA[] = {0x00E4, 0}, kZ[] = {'z', 0};
    if (ucol_strcoll(collator, kZ, -1, kA, -1) != UCOL_LESS) {
        return fail("Swedish does not sort a-umlaut after z");
    }
    ucol_close(collator);
    if (taken == 0) {
        return fail("ICU did not use the allocator it was given, so this program sees nothing");
    }

    pid_t child = fork();
    if (child == 0) {
        exit_when_given_back = 77;
        u_cleanup();
        _exit(0);
    }
    int how = 0;
    if (child < 0 || waitpid(child, &how, 0) != child || !WIFEXITED(how) || WEXITSTATUS(how) != 77) {
        return fail("the control: u_cleanup() called by hand gave no memory back, so this program would not see ICU's own call either");
    }

    if (atexit(main_has_returned) != 0) {
        return fail("atexit");
    }
    printf("ICU-END-CHECK: %d blocks taken, u_cleanup() by hand gives them back; now the program ends\n", taken);
    fflush(stdout);
    return 0;
}
