/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for minizip_ng: links in zip files; calls mz_zip_writer_add_buffer(), mz_zip_writer_create(), mz_zip_writer_open_file(), mz_zip_writer_close().
 */

#include <mz.h>
#include <mz_os.h>
#include <mz_strm.h>
#include <mz_zip.h>
#include <mz_zip_rw.h>

#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

enum { CHILD_SECONDS = 60, LONG_FOLDERS = 12, LONG_FOLDER_NAME = 250, LONG_TARGET_LETTERS = 1100, HUGE_PATH_LETTERS = 1000000 };

static const char TEXT[] = "a text inside the folder";

typedef struct {
  const char *name;
  const char *contents; /* of a link: its target */
  int is_link;
} entry;

static int32_t add(void *writer, const entry *e) {
  mz_zip_file info;
  memset(&info, 0, sizeof info);
  info.version_madeby = (uint16_t)((uint32_t)MZ_HOST_SYSTEM_UNIX << 8U | (uint32_t)MZ_VERSION_MADEBY_ZIP_VERSION);
  info.compression_method = MZ_COMPRESS_METHOD_STORE;
  info.filename = e->name;
  info.external_fa = (e->is_link ? (uint32_t)S_IFLNK | 0777U : (uint32_t)S_IFREG | 0644U) << 16U;
  return mz_zip_writer_add_buffer(writer, (void *)e->contents, (int32_t)strlen(e->contents), &info);
}

/* The ZIP file `made.zip`: a text and one more entry. */
static int make_zip(const entry *second) {
  const entry first = {"text.txt", TEXT, 0};
  void *writer = mz_zip_writer_create();
  if (writer == NULL) return -1;
  int32_t result = mz_zip_writer_open_file(writer, "made.zip", 0, 0);
  if (result == MZ_OK) result = add(writer, &first);
  if (result == MZ_OK) result = add(writer, second);
  if (result == MZ_OK) result = mz_zip_writer_close(writer);
  mz_zip_writer_delete(&writer);
  return result == MZ_OK ? 0 : -1;
}

static int32_t unpack(void) {
  void *reader = mz_zip_reader_create();
  if (reader == NULL) return MZ_MEM_ERROR;
  int32_t result = mz_zip_reader_open_file(reader, "made.zip");
  if (result == MZ_OK) result = mz_zip_reader_save_all(reader, "inside");
  mz_zip_reader_close(reader);
  mz_zip_reader_delete(&reader);
  return result;
}

static int is_there(const char *path) {
  struct stat status;
  return lstat(path, &status) == 0;
}

/* What a file holds, and where a link leads; an empty text when there is none. */
static const char *text_of(const char *path) {
  static char found[64];
  memset(found, 0, sizeof found);
  FILE *file = fopen(path, "re");
  if (file == NULL) return found;
  if (fread(found, 1, sizeof found - 1, file) == 0) found[0] = 0;
  fclose(file);
  return found;
}

static const char *target_of(const char *path) {
  static char found[PATH_MAX];
  memset(found, 0, sizeof found);
  if (readlink(path, found, sizeof found - 1) < 0) found[0] = 0;
  return found;
}

/* The cases with a file run in an empty folder: `made.zip` is unpacked into `inside`, and nothing may reach `outside`.
 * 0 = right, 1 = wrong, 2 = the library could not even make the ZIP file. */
static int link_beside_its_file(void) {
  const entry link = {"latest", "text.txt", 1};
  if (make_zip(&link) != 0) return 2;
  return !(unpack() == MZ_OK && strcmp(target_of("inside/latest"), "text.txt") == 0 && strcmp(text_of("inside/latest"), TEXT) == 0);
}

static int link_in_a_long_folder(void) {
  static char path[7 + LONG_FOLDERS * (LONG_FOLDER_NAME + 1) + 8] = "inside/";
  size_t length = 7;
  for (int folder = 0; folder < LONG_FOLDERS; folder++) {
    memset(path + length, 'a' + folder, LONG_FOLDER_NAME);
    length += LONG_FOLDER_NAME;
    path[length++] = '/';
  }
  snprintf(path + length, sizeof path - length, "link");
  const entry link = {path + 7, "text.txt", 1};
  if (make_zip(&link) != 0) return 2;
  return !(unpack() == MZ_OK && strcmp(target_of(path), "text.txt") == 0 && strcmp(text_of("inside/text.txt"), TEXT) == 0);
}

static int long_target_that_leaves_the_folder(void) {
  static char target[LONG_TARGET_LETTERS + 32];
  memset(target, 'a', LONG_TARGET_LETTERS);
  snprintf(target + LONG_TARGET_LETTERS, sizeof target - LONG_TARGET_LETTERS, "/../../outside/text.txt");
  const entry link = {"link", target, 1};
  if (make_zip(&link) != 0) return 2;
  return !(unpack() != MZ_OK && !is_there("inside/link") && strcmp(text_of("inside/text.txt"), TEXT) == 0);
}

static int file_in_the_place_of_an_old_link(void) {
  const entry report = {"report.txt", "new", 0};
  if (make_zip(&report) != 0 || mkdir("inside", 0755) != 0) return 2;
  if (symlink("../outside/report.txt", "inside/report.txt") != 0) return 2;
  return !(unpack() == MZ_OK && !is_there("outside/report.txt") && *target_of("inside/report.txt") == 0 && strcmp(text_of("inside/report.txt"), "new") == 0);
}

static int link_with_a_huge_path(void) {
  static char path[HUGE_PATH_LETTERS + 32] = "inside/";
  memset(path + 7, 'a', HUGE_PATH_LETTERS);
  snprintf(path + 7 + HUGE_PATH_LETTERS, 16, "/link");
  return mz_path_is_symlink_target_safe(path, "text.txt", "inside") != MZ_OK;
}

typedef struct {
  const char *name;
  int (*run)(void);
} test_case;

static void remove_folder(const char *folder) {
  const pid_t child = fork();
  if (child == 0) {
    execlp("rm", "rm", "-rf", "--", folder, (char *)NULL);
    _exit(127);
  }
  if (child > 0) waitpid(child, NULL, 0);
}

int main(void) {
  static const test_case cases[] = {
      {"a link to a file beside it", link_beside_its_file},
      {"a link in a folder with a path of 3,000 letters", link_in_a_long_folder},
      {"a link with a target of 1,100 letters that leaves the folder", long_target_that_leaves_the_folder},
      {"a file in the place of an old link that leads outside", file_in_the_place_of_an_old_link},
      {"a link with a path of a million letters", link_with_a_huge_path},
  };
  int failed = 0;
  for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
    char folder[] = "/tmp/minizip-links-XXXXXX";
    if (mkdtemp(folder) == NULL) return 1;
    fflush(stdout);
    const pid_t child = fork();
    if (child == 0) {
      alarm(CHILD_SECONDS);
      if (chdir(folder) != 0 || mkdir("outside", 0755) != 0) _exit(3);
      _exit(cases[i].run());
    }
    int status = 0;
    if (child < 0 || waitpid(child, &status, 0) != child) return 1;
    const int ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (WIFSIGNALED(status))
      fprintf(stderr, "MINIZIP-LINKS-CHECK: FAIL: %s: %s (signal %d)\n", cases[i].name, WTERMSIG(status) == SIGALRM ? "no answer in time" : "crashed", WTERMSIG(status));
    else
      fprintf(ok ? stdout : stderr, "MINIZIP-LINKS-CHECK: %s: %s (exit %d; 1 = wrong, 2 = no ZIP file made)\n", ok ? "OK" : "FAIL", cases[i].name, WEXITSTATUS(status));
    failed += !ok;
    remove_folder(folder);
  }
  printf("MINIZIP-LINKS-CHECK: %s\n", failed == 0 ? "PASS" : "FAIL");
  return failed == 0 ? 0 : 1;
}
