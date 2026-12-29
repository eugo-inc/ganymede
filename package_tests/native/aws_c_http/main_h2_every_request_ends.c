/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for aws_c_http: h2 every request ends; calls getsockname(), aws_mutex_lock(), aws_condition_variable_notify_all(), aws_mutex_unlock().
 */

#include <arpa/inet.h>
#include <aws/common/allocator.h>
#include <aws/common/byte_buf.h>
#include <aws/common/condition_variable.h>
#include <aws/common/mutex.h>
#include <aws/http/connection.h>
#include <aws/http/http.h>
#include <aws/http/request_response.h>
#include <aws/io/channel_bootstrap.h>
#include <aws/io/event_loop.h>
#include <aws/io/host_resolver.h>
#include <aws/io/socket.h>
#include <aws/io/stream.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

enum check { SERVER_ENDS_THE_CONNECTION, SERVER_ALLOWS_THE_UPLOAD_LATER, CANCEL_THEN_UPDATE_WINDOW };
enum { MANY_REQUESTS = 200, UPLOAD_BYTES = 5000, WAIT_SECONDS = 8 };

/* ------------------------------------------------------------- the server: HTTP/2 frames by hand */

enum frame_kind { DATA = 0, HEADERS = 1, SETTINGS = 4, PING = 6, GOAWAY = 7 };
static const uint8_t ACK = 1U, END_STREAM = 1U, END_HEADERS = 4U;
enum { INITIAL_WINDOW_SIZE = 4, NORMAL_WINDOW = 65535 };
static const uint8_t STATUS_200[] = {0x88}; /* HPACK's short form of ":status: 200" */

struct frame {
    enum frame_kind kind;
    uint8_t flags;
    uint32_t stream;
    const void *payload;
    size_t length;
};

struct server {
    enum check check;
    int listener;
    int connection;
    uint16_t port;
    pthread_t thread;
};

static bool s_read(int fd, uint8_t *to, size_t length) {
    return length == 0 || recv(fd, to, length, MSG_WAITALL) == (ssize_t)length;
}

static void s_send(int fd, struct frame frame) {
    uint8_t bytes[9 + 64] = {0, 0, (uint8_t)frame.length, (uint8_t)frame.kind, frame.flags};
    uint32_t stream = htonl(frame.stream);
    memcpy(bytes + 5, &stream, sizeof(stream));
    if (frame.length > 0) {
        memcpy(bytes + 9, frame.payload, frame.length);
    }
    (void)!send(fd, bytes, 9 + frame.length, MSG_NOSIGNAL);
}

static void s_allow_upload(struct server *server, uint32_t window) {
    uint8_t setting[6] = {0, INITIAL_WINDOW_SIZE};
    uint32_t value = htonl(window);
    memcpy(setting + 2, &value, sizeof(value));
    s_send(server->connection, (struct frame){.kind = SETTINGS, .payload = setting, .length = sizeof(setting)});
}

static void *s_serve_one_connection(void *arg) {
    struct server *server = arg;
    static uint8_t payload[1U << 16U];
    uint8_t head[24];
    int requests = 0;
    int fd = server->connection = accept(server->listener, NULL, NULL);
    bool is_open = fd >= 0 && s_read(fd, head, 24); /* the client's first 24 bytes say "this is HTTP/2" */
    if (is_open) {
        s_allow_upload(server, server->check == SERVER_ALLOWS_THE_UPLOAD_LATER ? 0 : NORMAL_WINDOW);
    }
    while (is_open && s_read(fd, head, 9)) {
        size_t length = ((size_t)head[0] << 16U) + ((size_t)head[1] << 8U) + head[2];
        enum frame_kind kind = head[3];
        bool is_ack = head[4] == ACK;                                /* of a SETTINGS or PING frame */
        bool is_last = kind == DATA && (head[4] % 2U) == END_STREAM; /* the lowest flag of a DATA frame */
        uint32_t stream = 0;
        memcpy(&stream, head + 5, sizeof(stream));
        stream = ntohl(stream);
        if (length > sizeof(payload) || !s_read(fd, payload, length)) {
            break;
        }
        const struct frame answer = {
            .kind = HEADERS,
            .flags = END_HEADERS + END_STREAM,
            .stream = stream,
            .payload = STATUS_200,
            .length = sizeof(STATUS_200),
        };
        if (kind == SETTINGS && !is_ack) {
            s_send(fd, (struct frame){.kind = SETTINGS, .flags = ACK});
        } else if (kind == PING && !is_ack) {
            s_send(fd, (struct frame){.kind = PING, .flags = ACK, .payload = payload, .length = 8});
        } else if (kind == HEADERS && server->check == SERVER_ENDS_THE_CONNECTION && ++requests == MANY_REQUESTS) {
            const uint32_t last_served_and_reason[2] = {htonl(1), 0};
            s_send(fd, (struct frame){.kind = GOAWAY, .payload = last_served_and_reason, .length = 8});
        } else if (kind == HEADERS && server->check == SERVER_ALLOWS_THE_UPLOAD_LATER) {
            usleep(300 * 1000); /* the client has found out by now that it must wait */
            s_allow_upload(server, NORMAL_WINDOW);
        } else if (kind == HEADERS && server->check == CANCEL_THEN_UPDATE_WINDOW) {
            struct frame first_part = answer;
            first_part.flags = END_HEADERS; /* the body is still to come */
            s_send(fd, first_part);
        } else if (is_last) {
            s_send(fd, answer);
        }
    }
    if (fd >= 0) {
        close(fd);
    }
    return NULL;
}

static bool s_start_server(struct server *server, enum check check) {
    struct sockaddr_in address = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    socklen_t length = sizeof(address);
    server->check = check;
    server->listener = socket(AF_INET, SOCK_STREAM, 0);
    if (bind(server->listener, (struct sockaddr *)&address, length) || listen(server->listener, 1) ||
        getsockname(server->listener, (struct sockaddr *)&address, &length)) {
        return false;
    }
    server->port = ntohs(address.sin_port);
    return pthread_create(&server->thread, NULL, s_serve_one_connection, server) == 0;
}

/* ---------------------------------------------------------------- the client: aws-c-http as it is */

struct client {
    struct aws_mutex lock;
    struct aws_condition_variable changed;
    struct aws_http_connection *connection;
    bool is_set_up, has_settings, is_closed;
    int ended;           /* requests that ended, in any way */
    int ended_as_wanted; /* ... with `wanted_error` and `wanted_status` */
    int wanted_error, wanted_status, wanted_count;
    enum check check;
};

static void s_set(struct client *client, bool *flag) {
    aws_mutex_lock(&client->lock);
    *flag = true;
    aws_condition_variable_notify_all(&client->changed);
    aws_mutex_unlock(&client->lock);
}

static void s_on_setup(struct aws_http_connection *connection, int error, void *user_data) {
    struct client *client = user_data;
    if (error) {
        printf("no connection: %s\n", aws_error_name(error));
    }
    client->connection = connection;
    s_set(client, &client->is_set_up);
}

static void s_on_shutdown(struct aws_http_connection *connection, int error, void *user_data) {
    (void)connection;
    (void)error;
    struct client *client = user_data;
    s_set(client, &client->is_closed);
}

static void s_on_settings(
    struct aws_http_connection *connection,
    const struct aws_http2_setting *settings,
    size_t count,
    void *user_data) {
    (void)connection;
    (void)settings;
    (void)count;
    struct client *client = user_data;
    s_set(client, &client->has_settings);
}

static int s_on_headers_done(struct aws_http_stream *stream, enum aws_http_header_block block, void *user_data) {
    (void)block;
    struct client *client = user_data;
    if (client->check == CANCEL_THEN_UPDATE_WINDOW) {
        /* This runs on the library's own thread, so nothing can work on the cancel between the two calls. */
        aws_http_stream_cancel(stream, AWS_ERROR_HTTP_STREAM_CANCELLED);
        aws_http_stream_update_window(stream, 1000);
    }
    return AWS_OP_SUCCESS;
}

static void s_on_complete(struct aws_http_stream *stream, int error, void *user_data) {
    struct client *client = user_data;
    int status = 0;
    (void)aws_http_stream_get_incoming_response_status(stream, &status);
    aws_mutex_lock(&client->lock);
    client->ended++;
    client->ended_as_wanted += error == client->wanted_error && status == client->wanted_status;
    aws_condition_variable_notify_all(&client->changed);
    aws_mutex_unlock(&client->lock);
}

static bool s_is_ready(void *user_data) {
    struct client *client = user_data;
    return client->is_set_up && (client->has_settings || client->connection == NULL);
}

static bool s_have_enough_ended(void *user_data) {
    struct client *client = user_data;
    return client->ended_as_wanted >= client->wanted_count;
}

static bool s_is_closed(void *user_data) {
    struct client *client = user_data;
    return client->is_closed;
}

static bool s_wait(struct client *client, aws_condition_predicate_fn *until) {
    aws_mutex_lock(&client->lock);
    (void)aws_condition_variable_wait_for_pred(
        &client->changed, &client->lock, (int64_t)WAIT_SECONDS * 1000000000, until, client);
    bool is_true = until(client);
    aws_mutex_unlock(&client->lock);
    return is_true;
}

static struct aws_http_stream *s_send_request(
    struct aws_allocator *allocator,
    struct client *client,
    struct aws_input_stream *body) {

#define HEADER(NAME, VALUE)                                                                                            \
    {.name = aws_byte_cursor_from_c_str(NAME), .value = aws_byte_cursor_from_c_str(VALUE)}
    const struct aws_http_header headers[] = {
        HEADER(":method", body != NULL ? "POST" : "GET"),
        HEADER(":scheme", "http"),
        HEADER(":path", "/"),
        HEADER(":authority", "localhost"),
    };
#undef HEADER
    struct aws_http_message *request = aws_http2_message_new_request(allocator);
    aws_http_message_add_header_array(request, headers, AWS_ARRAY_SIZE(headers));
    aws_http_message_set_body_stream(request, body);
    const struct aws_http_make_request_options options = {
        .self_size = sizeof(options),
        .request = request,
        .user_data = client,
        .on_response_header_block_done = s_on_headers_done,
        .on_complete = s_on_complete,
    };
    struct aws_http_stream *stream = aws_http_connection_make_request(client->connection, &options);
    aws_http_message_release(request);
    if (stream == NULL || aws_http_stream_activate(stream) != AWS_OP_SUCCESS) {
        printf("a request could not be sent: %s\n", aws_error_name(aws_last_error()));
        _exit(1);
    }
    return stream;
}

/* Whether `wanted_count` requests ended with `wanted_error` and `wanted_status` while the connection was open. */
static bool s_run(
    struct aws_allocator *allocator,
    struct aws_client_bootstrap *bootstrap,
    enum check check,
    const char *name,
    int requests,
    int wanted_count,
    int wanted_error,
    int wanted_status) {

    struct server server;
    struct client client = {
        .lock = AWS_MUTEX_INIT,
        .changed = AWS_CONDITION_VARIABLE_INIT,
        .wanted_count = wanted_count,
        .wanted_error = wanted_error,
        .wanted_status = wanted_status,
        .check = check,
    };
    printf("%s: ", name);
    if (!s_start_server(&server, check)) {
        perror("the test's own server");
        _exit(1);
    }
    const struct aws_socket_options socket_options = {
        .type = AWS_SOCKET_STREAM,
        .domain = AWS_SOCKET_IPV4,
        .connect_timeout_ms = WAIT_SECONDS * 1000,
    };
    const struct aws_http2_connection_options http2_options = {.on_remote_settings_change = s_on_settings};
    struct aws_http_client_connection_options options = AWS_HTTP_CLIENT_CONNECTION_OPTIONS_INIT;
    options.allocator = allocator;
    options.bootstrap = bootstrap;
    options.host_name = aws_byte_cursor_from_c_str("127.0.0.1");
    options.port = server.port;
    options.socket_options = &socket_options;
    options.prior_knowledge_http2 = true; /* HTTP/2 without TLS */
    options.http2_options = &http2_options;
    options.manual_window_management = check == CANCEL_THEN_UPDATE_WINDOW;
    options.initial_window_size = NORMAL_WINDOW;
    options.user_data = &client;
    options.on_setup = s_on_setup;
    options.on_shutdown = s_on_shutdown;
    if (aws_http_client_connect(&options) != AWS_OP_SUCCESS || !s_wait(&client, s_is_ready) ||
        client.connection == NULL) {
        printf("no HTTP/2 connection to the test's own server\n");
        _exit(1);
    }

    static uint8_t upload[UPLOAD_BYTES];
    struct aws_byte_cursor upload_cursor = aws_byte_cursor_from_array(upload, sizeof(upload));
    struct aws_input_stream *body =
        check == SERVER_ALLOWS_THE_UPLOAD_LATER ? aws_input_stream_new_from_cursor(allocator, &upload_cursor) : NULL;
    struct aws_http_stream *streams[MANY_REQUESTS];
    for (int i = 0; i < requests; i++) {
        streams[i] = s_send_request(allocator, &client, body);
    }

    bool is_good = s_wait(&client, s_have_enough_ended);
    aws_mutex_lock(&client.lock);
    int ended_as_wanted = client.ended_as_wanted;
    int ended_otherwise = client.ended - client.ended_as_wanted;
    aws_mutex_unlock(&client.lock);

    aws_http_connection_close(client.connection);
    if (!s_wait(&client, s_is_closed)) {
        printf("FAULT, the connection did not close\n");
        _exit(1); /* the library's thread still works on this connection: a clean end is no longer possible */
    }
    is_good = is_good && client.ended == requests;
    printf(
        "%s, %d of %d requests ended as they must (%s, status %d), %d in another way; %d of %d after the connection "
        "had closed\n",
        is_good ? "OK" : "FAULT",
        ended_as_wanted,
        wanted_count,
        wanted_error ? aws_error_name(wanted_error) : "no error",
        wanted_status,
        ended_otherwise,
        client.ended,
        requests);
    for (int i = 0; i < requests; i++) {
        aws_http_stream_release(streams[i]);
    }
    aws_http_connection_release(client.connection);
    aws_input_stream_release(body);
    pthread_join(server.thread, NULL);
    close(server.listener);
    return is_good;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0); /* what was found stays readable when a later check ends the program */
    struct aws_allocator *allocator = aws_default_allocator();
    aws_http_library_init(allocator);
    struct aws_event_loop_group *event_loops = aws_event_loop_group_new_default(allocator, 1, NULL);
    struct aws_host_resolver_default_options resolver_options = {.max_entries = 8, .el_group = event_loops};
    struct aws_host_resolver *resolver = aws_host_resolver_new_default(allocator, &resolver_options);
    struct aws_client_bootstrap_options bootstrap_options = {
        .event_loop_group = event_loops,
        .host_resolver = resolver,
    };
    struct aws_client_bootstrap *bootstrap = aws_client_bootstrap_new(allocator, &bootstrap_options);

    /* The server serves stream 1, the first request, and never answers it: it ends when the connection is closed. */
    bool goaway_is_good = s_run(
        allocator,
        bootstrap,
        SERVER_ENDS_THE_CONNECTION,
        "the server ends the connection",
        MANY_REQUESTS,
        MANY_REQUESTS - 1,
        AWS_ERROR_HTTP_GOAWAY_RECEIVED,
        0);
    bool upload_is_good = s_run(
        allocator, bootstrap, SERVER_ALLOWS_THE_UPLOAD_LATER, "the server allows the upload later", 1, 1, 0, 200);
    bool cancel_is_good = s_run(
        allocator,
        bootstrap,
        CANCEL_THEN_UPDATE_WINDOW,
        "cancel, then update the window",
        1,
        1,
        AWS_ERROR_HTTP_STREAM_CANCELLED,
        200);

    aws_client_bootstrap_release(bootstrap);
    aws_host_resolver_release(resolver);
    aws_event_loop_group_release(event_loops);
    aws_http_library_clean_up();
    bool is_good = goaway_is_good && upload_is_good && cancel_is_good;
    printf("aws_c_http HTTP/2 test %s\n", is_good ? "OK" : "FAILED");
    return is_good ? 0 : 1;
}
