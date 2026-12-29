/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for fontconfig: security; calls FcConfigCreate(), FcConfigParseAndLoadFromMemory(), FcDirCacheRead(), FcDirCacheLoad().
 */

#include <fontconfig/fontconfig.h>

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { kMd5 = 32, kPath = 512 };

static char base[] = "/tmp/demo-fontconfig-XXXXXX";

static int fail(const char *what) {
    fprintf(stderr, "FONTCONFIG-SECURITY-CHECK: FAIL: %s\n", what);
    return 1;
}

static int write_file(const char *path, const char *text) {
    FILE *file = fopen(path, "w");
    if (file == NULL) {
        return -1;
    }
    fputs(text, file);
    return fclose(file);
}

/* 1: fontconfig takes the cache file that `uuid` leads to; 0: it does not; -1: the check itself went wrong. */
static int is_taken(int number, const char *uuid) {
    char cache[kPath], other[kPath], victim[kPath], path[kPath], text[2 * kPath];
    snprintf(cache, sizeof cache, "%s/cache%d", base, number);
    snprintf(other, sizeof other, "%s/other%d", base, number);
    snprintf(victim, sizeof victim, "%s/victim%d", base, number);
    snprintf(path, sizeof path, "%s/x", cache);
    if (mkdir(cache, 0755) != 0 || mkdir(path, 0755) != 0 || mkdir(other, 0755) != 0 || mkdir(victim, 0755) != 0) {
        return -1;
    }
    FcConfig *config = FcConfigCreate();
    snprintf(text, sizeof text, "<fontconfig><cachedir>%s</cachedir></fontconfig>", cache);
    if (config == NULL || !FcConfigParseAndLoadFromMemory(config, (const FcChar8 *)text, FcTrue)) {
        return -1;
    }
    FcCache *written = FcDirCacheRead((const FcChar8 *)other, FcTrue, config);
    FcChar8 *name = NULL;
    FcCache *found = FcDirCacheLoad((const FcChar8 *)other, config, &name);
    if (written == NULL || found == NULL || name == NULL) {
        return -1;
    }
    FcDirCacheUnload(written);
    FcDirCacheUnload(found);
    const char *file = strrchr((const char *)name, '/');
    if (file == NULL || strlen(file) < 1 + kMd5) {
        return -1;
    }
    snprintf(path, sizeof path, "%s/%s%s", cache, uuid, file + 1 + kMd5);
    if (rename((const char *)name, path) != 0) {
        return -1;
    }
    FcStrFree(name);
    snprintf(path, sizeof path, "%s/.uuid", victim);
    struct stat times;
    if (write_file(path, uuid) != 0 || stat(other, &times) != 0) {
        return -1;
    }
    /* A cache is for a folder of the same age. */
    struct timespec both[2] = {times.st_atim, times.st_mtim};
    if (utimensat(AT_FDCWD, victim, both, 0) != 0) {
        return -1;
    }
    FcCache *taken = FcDirCacheLoad((const FcChar8 *)victim, config, NULL);
    int answer = taken != NULL;
    if (taken != NULL) {
        FcDirCacheUnload(taken);
    }
    FcConfigDestroy(config);
    return answer;
}

int main(void) {
    static const char *const kNoUuid[] = {"x/../7b1d5a3e-0c4f-4a2b-9d6e-1f2a3b4", "7b1d5a3e-0c4f-4a2b-9d6e-1f2a3b4c5d6g"};
    if (mkdtemp(base) == NULL) {
        return fail("no folder to work in");
    }
    int proper = is_taken(0, "7b1d5a3e-0c4f-4a2b-9d6e-1f2a3b4c5d6e");
    if (proper != 1) {
        return fail(proper == 0 ? "a proper UUID is no longer read, so this check proves nothing" : "the check cannot be set up");
    }
    for (int i = 0; i < 2; i++) {
        int taken = is_taken(i + 1, kNoUuid[i]);
        if (taken != 0) {
            fprintf(stderr, "FONTCONFIG-SECURITY-CHECK: .uuid holds '%s'\n", kNoUuid[i]);
            return fail(taken == 1 ? "fontconfig takes the file it leads to for its cache" : "the check cannot be set up");
        }
    }
    char command[kPath];
    snprintf(command, sizeof command, "rm -r '%s'", base);
    if (system(command) != 0) {
        return fail("the folder cannot be removed");
    }
    printf("FONTCONFIG-SECURITY-CHECK: PASS: only a proper UUID leads to a cache file\n");
    return 0;
}
