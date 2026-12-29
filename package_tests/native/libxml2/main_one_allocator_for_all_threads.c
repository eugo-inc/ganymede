/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for libxml2: one allocator for all threads; calls atomic_fetch_add(), atomic_load(), xmlMalloc(), xmlFree().
 */

#include <libxml/parser.h>
#include <libxml/xmlmemory.h>

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static atomic_int taken = 0;
static atomic_int given_back = 0;

static void *take(size_t size) {
    atomic_fetch_add(&taken, 1);
    return malloc(size);
}

static void give_back(void *memory) {
    if (memory != NULL) {
        atomic_fetch_add(&given_back, 1);
    }
    free(memory);
}

static void *resize(void *memory, size_t size) {
    if (memory == NULL) {
        atomic_fetch_add(&taken, 1);
    }
    return realloc(memory, size);
}

static char *copy(const char *text) {
    atomic_fetch_add(&taken, 1);
    return strdup(text);
}

static const char *second_thread_says = NULL;

static void *second_thread(void *document) {
    int before = atomic_load(&taken);
    void *memory = xmlMalloc(100);
    if (memory == NULL || atomic_load(&taken) != before + 1) {
        second_thread_says = "the second thread's memory does not come from the allocator that xmlMemSetup() was given in the first (LIBXML2_WITH_THREAD_ALLOC)";
        return NULL;
    }
    before = atomic_load(&given_back);
    xmlFree(memory);
    if (atomic_load(&given_back) != before + 1) {
        second_thread_says = "the second thread's xmlFree() is not the one that xmlMemSetup() was given in the first";
        return NULL;
    }
    xmlFreeDoc(document);
    return NULL;
}

int main(void) {
    if (xmlMemSetup(give_back, take, resize, copy) != 0) {
        fprintf(stderr, "LIBXML2-ALLOCATOR-CHECK: FAIL: xmlMemSetup() refused\n");
        return 1;
    }
    xmlInitParser();
    static const char kText[] = "<a><b name=\"x\">text</b></a>";
    xmlDocPtr document = xmlReadMemory(kText, (int)sizeof(kText) - 1, "a.xml", NULL, 0);
    if (document == NULL || atomic_load(&taken) == 0) {
        fprintf(stderr, "LIBXML2-ALLOCATOR-CHECK: FAIL: the first thread did not use the allocator it had set\n");
        return 1;
    }

    pthread_t thread;
    if (pthread_create(&thread, NULL, second_thread, document) != 0 || pthread_join(thread, NULL) != 0) {
        fprintf(stderr, "LIBXML2-ALLOCATOR-CHECK: FAIL: no second thread\n");
        return 1;
    }
    if (second_thread_says != NULL) {
        fprintf(stderr, "LIBXML2-ALLOCATOR-CHECK: FAIL: %s\n", second_thread_says);
        return 1;
    }
    xmlCleanupParser();
    printf("LIBXML2-ALLOCATOR-CHECK: OK: one xmlMemSetup() counts for both threads (%d blocks taken, %d given back)\n",
           atomic_load(&taken), atomic_load(&given_back));
    return 0;
}
