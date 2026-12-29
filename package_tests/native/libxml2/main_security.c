/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for libxml2: security; calls xmlReaderNewMemory(), xmlTextReaderRead(), xmlReaderForMemory(), xmlTextReaderMoveToFirstAttribute().
 */

#include <libxml/parser.h>
#include <libxml/xmlmemory.h>
#include <libxml/xmlreader.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef union {
    struct {
        size_t size;
        uint64_t state;
    } is;
    max_align_t align;
} Header;

static const uint64_t kInUse = 0x6575676F2D757365u, kFreed = 0x6575676F2D667265u;
static int twice_freed = 0;

static void *take(size_t size) {
    Header *header = malloc(sizeof(Header) + size);
    if (header == NULL) {
        return NULL;
    }
    header->is.size = size;
    header->is.state = kInUse;
    return header + 1;
}

static void give_back(void *memory) {
    if (memory == NULL) {
        return;
    }
    Header *header = (Header *)memory - 1;
    if (header->is.state != kInUse) {
        twice_freed++;
        return;
    }
    header->is.state = kFreed;
    memset(memory, 0xDD, header->is.size);
}

static void *resize(void *memory, size_t size) {
    void *larger = take(size);
    if (memory != NULL && larger != NULL) {
        size_t old = ((Header *)memory - 1)->is.size;
        memcpy(larger, memory, old < size ? old : size);
        give_back(memory);
    }
    return larger;
}

static char *copy(const char *text) {
    size_t size = strlen(text) + 1;
    char *memory = take(size);
    return memory == NULL ? NULL : memcpy(memory, text, size);
}

static void no_message(void *data, const xmlError *error) {
    (void)data;
    (void)error;
}

static int fail(const char *report, const char *what) {
    fprintf(stderr, "LIBXML2-SECURITY-CHECK: FAIL: %s: %s\n", report, what);
    return 1;
}

static const char kGood[] = "<!DOCTYPE b [<!ELEMENT b (c)><!ELEMENT c EMPTY>]><b><c/></b>";

static int again(xmlTextReaderPtr reader, const char *text, int options) {
    return xmlReaderNewMemory(reader, text, (int)strlen(text), NULL, NULL, options);
}

static int read_all(xmlTextReaderPtr reader) {
    int rc;
    while ((rc = xmlTextReaderRead(reader)) == 1) {
    }
    return rc;
}

/* Reads `first` to its end or to the point where `stop` says so, gives the reader a good document, and reads that. */
static int check(const char *report, const char *first, int options, int stop_at_namespace, int keep) {
    xmlTextReaderPtr reader = xmlReaderForMemory(first, (int)strlen(first), NULL, NULL, options);
    xmlDocPtr kept = NULL;
    int failed = 0;
    if (reader == NULL) {
        return fail(report, "no reader");
    }
    if (stop_at_namespace) {
        if (xmlTextReaderRead(reader) != 1 || xmlTextReaderMoveToFirstAttribute(reader) != 1 ||
            xmlTextReaderReadAttributeValue(reader) != 1) {
            return fail(report, "the namespace declaration has no value");
        }
    } else {
        read_all(reader);
    }
    if (keep && (kept = xmlTextReaderCurrentDoc(reader)) == NULL) {
        return fail(report, "no document to keep");
    }
    if (again(reader, kGood, options) != 0 || read_all(reader) != 0) {
        failed = fail(report, "a good document is refused after the first one");
    } else if (keep && kept->type != XML_DOCUMENT_NODE) {
        failed = fail(report, "the document the program keeps was freed");
    }
    if (failed == 0) {
        xmlFreeTextReader(reader);
        xmlFreeDoc(kept);
    }
    if (failed == 0 && twice_freed != 0) {
        failed = fail(report, "memory was freed twice");
    }
    return failed;
}

int main(void) {
    if (xmlMemSetup(give_back, take, resize, copy) != 0) {
        return fail("start", "libxml2 does not take the memory functions");
    }
    xmlInitParser();
    xmlSetStructuredErrorFunc(NULL, no_message);
    int failures = check("CVE-2026-137069", "<a><b></a>", 0, 0, 0);
    failures += check("a document the program keeps", "<a><b/></a>", 0, 0, 1);
    failures += check("CVE-2026-137068", "<a xmlns:n=\"urn:n\"><b/></a>", 0, 1, 0);
    failures += check("CVE-2026-137067", "<!DOCTYPE a [<!ELEMENT a (b)><!ELEMENT b (c)><!ELEMENT c EMPTY>]><a><b><c/>",
                      XML_PARSE_DTDVALID, 0, 0);
    if (failures != 0) {
        return 1;
    }
    printf("LIBXML2-SECURITY-CHECK: PASS: a reader is used again without a trace of the first document\n");
    return 0;
}
