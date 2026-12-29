/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for libgit2: sha256; calls git_error_last(), git_repository_init_options_init(), git_repository_init_ext(), git_blob_create_from_buffer().
 */

#include <git2.h>
#include <git2/sys/repository.h>

#include <ftw.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define EMPTY_BLOB_SHA1 "e69de29bb2d1d6434b8b29ae775ad8c2e48c5391"
#define EMPTY_BLOB_SHA256 "473a0f4c3be8a93681a267e3b1e9a7dcda1185436fe141f7749120a303721813"

static int failures = 0;

static void check(int passed, const char *what) {
    const git_error *error = git_error_last();
    if (passed) {
        printf("ok: %s\n", what);
        return;
    }
    fprintf(stderr, "FAIL: %s (libgit2 says: %s)\n", what,
            (error != NULL && error->message != NULL) ? error->message : "nothing");
    failures++;
}

static int remove_entry(const char *path, const struct stat *status, int type, struct FTW *walk) {
    (void)status;
    (void)type;
    (void)walk;
    return remove(path);
}

static void check_option_struct(void) {
    struct {
        git_repository_init_options options;
        unsigned char behind[64];
    } probe;
    size_t i;
    int intact = 1;

    memset(&probe, 0xA5, sizeof(probe));
    check(git_repository_init_options_init(&probe.options, GIT_REPOSITORY_INIT_OPTIONS_VERSION) == 0,
          "the library initialises git_repository_init_options");
    check(probe.options.version == GIT_REPOSITORY_INIT_OPTIONS_VERSION && (int)probe.options.oid_type == 0 &&
              (int)probe.options.refdb_type == 0,
          "it clears the struct to its last field (oid_type, refdb_type)");
    for (i = 0; i < sizeof(probe.behind); i++) {
        intact = intact && probe.behind[i] == 0xA5;
    }
    check(intact, "it writes nothing behind the struct the headers describe");
}

static void check_repository(const char *folder, git_oid_t oid_type, git_refdb_t refdb_type, const char *label,
                             size_t hex_digits, const char *empty_blob) {
    char path[4096], what[256], hex[GIT_OID_MAX_HEXSIZE + 1];
    git_repository_init_options options = GIT_REPOSITORY_INIT_OPTIONS_INIT;
    git_repository *repository = NULL;
    git_signature *author = NULL;
    git_index *index = NULL;
    git_tree *tree = NULL;
    git_commit *commit = NULL;
    git_config *config = NULL;
    git_buf storage = GIT_BUF_INIT;
    git_oid blob_id, tree_id, commit_id, head_id;
    int rc;

    snprintf(path, sizeof(path), "%s/%s", folder, label);
    options.flags = (uint32_t)GIT_REPOSITORY_INIT_MKPATH | (uint32_t)GIT_REPOSITORY_INIT_NO_REINIT;
    options.initial_head = "main";
    options.oid_type = oid_type;
    options.refdb_type = refdb_type;
    snprintf(what, sizeof(what), "%s: a repository is made", label);
    rc = git_repository_init_ext(&repository, path, &options);
    check(rc == 0, what);
    if (rc != 0) {
        return;
    }

    snprintf(what, sizeof(what), "%s: the empty blob has git's id", label);
    rc = git_blob_create_from_buffer(&blob_id, repository, "", 0);
    check(rc == 0 && strcmp(git_oid_tostr(hex, sizeof(hex), &blob_id), empty_blob) == 0, what);

    rc = git_repository_index(&index, repository);
    rc = rc != 0 ? rc : git_index_write_tree(&tree_id, index);
    rc = rc != 0 ? rc : git_tree_lookup(&tree, repository, &tree_id);
    rc = rc != 0 ? rc : git_signature_new(&author, "Demo Tester", "tester@example.org", 1704164645, 0);
    rc = rc != 0 ? rc : git_commit_create(&commit_id, repository, "HEAD", author, author, NULL, label, tree, 0, NULL);
    snprintf(what, sizeof(what), "%s: a commit is written", label);
    check(rc == 0, what);
    git_repository_free(repository);
    repository = NULL;

    rc = rc != 0 ? rc : git_repository_open(&repository, path);
    snprintf(what, sizeof(what), "%s: opened again, it has the object format it was made with", label);
    check(rc == 0 && git_repository_oid_type(repository) == oid_type, what);
    rc = rc != 0 ? rc : git_reference_name_to_id(&head_id, repository, "HEAD");
    rc = rc != 0 ? rc : git_commit_lookup(&commit, repository, &head_id);
    snprintf(what, sizeof(what), "%s: HEAD leads to that commit, whose id has %zu hex digits", label, hex_digits);
    check(rc == 0 && git_oid_equal(&head_id, &commit_id) && strcmp(git_commit_message(commit), label) == 0 &&
              strlen(git_oid_tostr(hex, sizeof(hex), &head_id)) == hex_digits,
          what);

    /* The reference store as the repository's own settings file names it: absent means "files". */
    rc = git_repository_config_snapshot(&config, repository);
    if (rc == 0 && git_config_get_string_buf(&storage, config, "extensions.refstorage") != 0) {
        storage.ptr = NULL;
    }
    snprintf(what, sizeof(what), "%s: its references are stored as asked", label);
    check(rc == 0 && (refdb_type == GIT_REFDB_REFTABLE ? (storage.ptr != NULL && strcmp(storage.ptr, "reftable") == 0)
                                                       : (storage.ptr == NULL || strcmp(storage.ptr, "files") == 0)),
          what);

    git_buf_dispose(&storage);
    git_config_free(config);
    git_commit_free(commit);
    git_tree_free(tree);
    git_index_free(index);
    git_signature_free(author);
    git_repository_free(repository);
}

int main(void) {
    char folder[] = "/tmp/demo-libgit2-XXXXXX";

    if (git_libgit2_init() < 1) {
        fprintf(stderr, "FAIL: git_libgit2_init\n");
        return 100;
    }
    if (mkdtemp(folder) == NULL) {
        fprintf(stderr, "FAIL: no temporary folder\n");
        return 101;
    }
    /* Only this program's own settings: not the machine's, not the user's (safe.directory, templates, defaults). */
    git_libgit2_opts(GIT_OPT_SET_SEARCH_PATH, GIT_CONFIG_LEVEL_SYSTEM, "");
    git_libgit2_opts(GIT_OPT_SET_SEARCH_PATH, GIT_CONFIG_LEVEL_XDG, "");
    git_libgit2_opts(GIT_OPT_SET_SEARCH_PATH, GIT_CONFIG_LEVEL_GLOBAL, "");

    check_option_struct();
    check_repository(folder, GIT_OID_SHA1, GIT_REFDB_FILES, "sha1-files", 40, EMPTY_BLOB_SHA1);
    check_repository(folder, GIT_OID_SHA256, GIT_REFDB_FILES, "sha256-files", 64, EMPTY_BLOB_SHA256);
    check_repository(folder, GIT_OID_SHA1, GIT_REFDB_REFTABLE, "sha1-reftable", 40, EMPTY_BLOB_SHA1);
    check_repository(folder, GIT_OID_SHA256, GIT_REFDB_REFTABLE, "sha256-reftable", 64, EMPTY_BLOB_SHA256);

    nftw(folder, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
    git_libgit2_shutdown();
    if (failures == 0) {
        printf("libgit2 SHA-256 and reftable probe OK\n");
    }
    return failures;
}
