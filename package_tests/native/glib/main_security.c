/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for glib: security; calls g_main_loop_quit(), socketpair(), g_socket_new_from_fd(), g_thread_new().
 */

#include <gio/gio.h>

#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

static int fail(const char *report, const char *what) {
    fprintf(stderr, "GLIB-SECURITY-CHECK: FAIL: %s: %s\n", report, what);
    return 1;
}

static gboolean say(int peer, const char *bytes, size_t size) {
    return write(peer, bytes, size) == (ssize_t)size;
}

/* The peer: it signs in without a name and then announces a message of 120 MB. */
static gpointer peer_thread(gpointer data) {
    int peer = GPOINTER_TO_INT(data);
    char answer[256];
    if (!say(peer, "\0AUTH ANONYMOUS\r\n", 17) || read(peer, answer, sizeof answer) <= 0 || !say(peer, "BEGIN\r\n", 7)) {
        return GINT_TO_POINTER(1);
    }
    guint32 header[4] = {0, GUINT32_TO_LE(120u << 20), GUINT32_TO_LE(1), GUINT32_TO_LE(8)};
    memcpy(header, "l\1\0\1", 4); /* little endian, a call, no flags, version 1 */
    return GINT_TO_POINTER(say(peer, (const char *)header, sizeof header) ? 0 : 1);
}

static void on_closed(GDBusConnection *connection, gboolean by_peer, GError *error, gpointer loop) {
    (void)connection;
    (void)by_peer;
    (void)error;
    g_main_loop_quit(loop);
}

static gboolean on_too_late(gpointer data) {
    *(gboolean *)data = TRUE;
    return G_SOURCE_REMOVE;
}

static int check_message_length(void) {
    const char *report = "CVE-2026-140063";
    int ends[2];
    GError *error = NULL;
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, ends) != 0) {
        return fail(report, "no pair of sockets");
    }
    GSocket *socket = g_socket_new_from_fd(ends[0], &error);
    if (socket == NULL) {
        return fail(report, error->message);
    }
    GThread *peer = g_thread_new("peer", peer_thread, GINT_TO_POINTER(ends[1]));
    char *guid = g_dbus_generate_guid();
    GDBusConnection *connection = g_dbus_connection_new_sync(
        G_IO_STREAM(g_socket_connection_factory_create_connection(socket)), guid,
        G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_SERVER | G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_ALLOW_ANONYMOUS |
            G_DBUS_CONNECTION_FLAGS_DELAY_MESSAGE_PROCESSING,
        NULL, NULL, &error);
    if (connection == NULL) {
        return fail(report, error->message);
    }
    /* From here on the program gets 48 MB more memory and no more. */
    unsigned long pages = 0;
    FILE *statm = fopen("/proc/self/statm", "r");
    struct rlimit before;
    if (statm == NULL || fscanf(statm, "%lu", &pages) != 1 || fclose(statm) != 0 || getrlimit(RLIMIT_AS, &before) != 0) {
        return fail(report, "the size of the program cannot be read");
    }
    struct rlimit now = {pages * (unsigned long)sysconf(_SC_PAGESIZE) + (48u << 20), before.rlim_max};
    gboolean is_too_late = FALSE;
    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    g_signal_connect(connection, "closed", G_CALLBACK(on_closed), loop);
    guint timer = g_timeout_add_seconds(5, on_too_late, &is_too_late);
    if (setrlimit(RLIMIT_AS, &now) != 0) {
        return fail(report, "the memory limit cannot be set");
    }
    g_dbus_connection_start_message_processing(connection);
    while (!g_dbus_connection_is_closed(connection) && !is_too_late) {
        g_main_context_iteration(NULL, TRUE);
    }
    setrlimit(RLIMIT_AS, &before);
    if (is_too_late) {
        return fail(report, "the peer that announces 120 MB is not cut off");
    }
    g_source_remove(timer);
    if (GPOINTER_TO_INT(g_thread_join(peer)) != 0) {
        return fail(report, "the peer could not say its part");
    }
    g_free(guid);
    return 0;
}

static int check_replace(void) {
    const char *report = "CVE-2026-86469";
    char folder[] = "/tmp/demo-glib-XXXXXX";
    GError *error = NULL;
    if (mkdtemp(folder) == NULL) {
        return fail(report, "no folder to work in");
    }
    char *name = g_build_filename(folder, "file", NULL);
    if (!g_file_set_contents(name, "old", -1, &error) || chmod(name, 0666) != 0 || chmod(folder, 0555) != 0) {
        return fail(report, "the file cannot be made");
    }
    uid_t user = geteuid();
    if (user == 0 && seteuid(65534) != 0) { /* root may write everywhere */
        return fail(report, "the user cannot be changed");
    }
    GFile *file = g_file_new_for_path(name);
    GFileOutputStream *stream = g_file_replace(file, NULL, FALSE, G_FILE_CREATE_REPLACE_DESTINATION, NULL, &error);
    if (user == 0 && seteuid(0) != 0) {
        return fail(report, "the user cannot be changed back");
    }
    if (stream != NULL) {
        return fail(report, "a file in a folder without the right to write was replaced");
    }
    int failed = 0;
    if (strstr(error->message, "removing old file") != NULL) {
        failed = fail(report, "GLib still opens the file again when it may not write to the folder");
    }
    chmod(folder, 0755);
    unlink(name);
    rmdir(folder);
    g_error_free(error);
    g_object_unref(file);
    g_free(name);
    return failed;
}

int main(void) {
    if (glib_check_version(2, 90, 3) != NULL) {
        return fail("version", "the loaded GLib is older than 2.90.3");
    }
    if (check_replace() != 0 || check_message_length() != 0) {
        return 1;
    }
    printf("GLIB-SECURITY-CHECK: PASS: a peer cannot stop the program, and no name is opened a second time\n");
    return 0;
}
