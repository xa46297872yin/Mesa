#define _POSIX_C_SOURCE 200809L

#include "mesa.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#define MAX_HEADER_BYTES (64u * 1024u)
#define MAX_BODY_BYTES (2u * 1024u * 1024u)

static const char *ROOT_TEXT =
    "Mesa terminal UI\r\n"
    "Run: mesa ui\r\n"
    "Frontend: C11-built ANSI terminal UI\r\n";

static bool send_all(int fd, const char *data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, data + sent, len - sent, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        sent += (size_t)n;
    }
    return true;
}

static void send_response(int fd, int code, const char *reason,
                          const char *content_type, const char *lang_status,
                          const char *body, size_t body_len) {
    MesaString head;
    mesa_string_init(&head);
    mesa_string_appendf(&head,
                        "HTTP/1.1 %d %s\r\nContent-Type: %s\r\n"
                        "Content-Length: %zu\r\nConnection: close\r\n",
                        code, reason, content_type, body_len);
    if (lang_status) {
        mesa_string_appendf(&head, "X-Lang-Status: %s\r\n", lang_status);
    }
    mesa_string_append(&head, "\r\n");
    (void)send_all(fd, head.data ? head.data : "", head.len);
    (void)send_all(fd, body, body_len);
    mesa_string_free(&head);
}

static void send_text(int fd, int code, const char *reason, const char *text) {
    send_response(fd, code, reason, "text/plain; charset=utf-8", NULL, text,
                  strlen(text));
}

static const char *find_bytes(const char *haystack, size_t hay_len,
                              const char *needle, size_t needle_len) {
    if (!needle_len || hay_len < needle_len) return NULL;
    for (size_t i = 0; i + needle_len <= hay_len; i++) {
        if (memcmp(haystack + i, needle, needle_len) == 0) {
            return haystack + i;
        }
    }
    return NULL;
}

static void json_escape(MesaString *out, const char *text) {
    if (!text) return;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        switch (*p) {
            case '"': mesa_string_append(out, "\\\""); break;
            case '\\': mesa_string_append(out, "\\\\"); break;
            case '\n': mesa_string_append(out, "\\n"); break;
            case '\r': mesa_string_append(out, "\\r"); break;
            case '\t': mesa_string_append(out, "\\t"); break;
            case '\b': mesa_string_append(out, "\\b"); break;
            case '\f': mesa_string_append(out, "\\f"); break;
            default:
                if (*p < 0x20) {
                    mesa_string_appendf(out, "\\u%04x", (unsigned)*p);
                } else {
                    mesa_string_append_char(out, (char)*p);
                }
                break;
        }
    }
}

static void json_quoted(MesaString *out, const char *text) {
    mesa_string_append_char(out, '"');
    json_escape(out, text);
    mesa_string_append_char(out, '"');
}

static char *grid_json(const MesaReport *report) {
    MesaString grid;
    MesaString cells;
    MesaString shows;
    MesaString response;
    mesa_string_init(&grid);
    mesa_string_init(&cells);
    mesa_string_init(&shows);
    mesa_string_init(&response);
    bool first = true;
    for (size_t i = 0; i < report->cell_count; i++) {
        const MesaCellView *cell = &report->cells[i];
        if (!cell->display[0] || strcmp(cell->display, "#ERR") == 0) continue;
        if (!first) mesa_string_append_char(&grid, ',');
        first = false;
        MesaString line;
        mesa_string_init(&line);
        mesa_string_appendf(&line, "%s | %s", cell->name, cell->display);
        json_quoted(&grid, line.data);
        mesa_string_free(&line);
    }
    for (size_t i = 0; i < report->cell_count; i++) {
        const MesaCellView *cell = &report->cells[i];
        if (i) mesa_string_append_char(&cells, ',');
        mesa_string_append(&cells, "{\"name\":");
        json_quoted(&cells, cell->name);
        mesa_string_append(&cells, ",\"source\":");
        json_quoted(&cells, cell->source);
        mesa_string_append(&cells, ",\"display\":");
        json_quoted(&cells, cell->display);
        mesa_string_appendf(&cells, ",\"formula\":%s}",
                            cell->formula ? "true" : "false");
    }
    for (size_t i = 0; i < report->show_count; i++) {
        const MesaShowView *show = &report->shows[i];
        if (i) mesa_string_append_char(&shows, ',');
        mesa_string_append(&shows, "{\"name\":");
        json_quoted(&shows, show->name);
        mesa_string_append(&shows, ",\"display\":");
        json_quoted(&shows, show->display);
        mesa_string_append_char(&shows, '}');
    }
    mesa_string_appendf(&response, "{\"status\":\"%s\",\"error\":",
                        report->error.message ? "error" : "ok");
    if (report->error.message) {
        json_quoted(&response, report->error.message);
        mesa_string_appendf(&response, ",\"line\":%zu", report->error.line);
    } else {
        mesa_string_append(&response, "null,\"line\":null");
    }
    mesa_string_append(&response, ",\"output\":");
    json_quoted(&response, report->output ? report->output : "");
    mesa_string_appendf(&response, ",\"grid\":[%s],\"cells\":[%s],\"shows\":[%s]}",
                        grid.data ? grid.data : "",
                        cells.data ? cells.data : "",
                        shows.data ? shows.data : "");
    mesa_string_free(&grid);
    mesa_string_free(&cells);
    mesa_string_free(&shows);
    return mesa_string_take(&response);
}

static bool header_name_is(const char *line, size_t line_len,
                           const char *name) {
    size_t n = strlen(name);
    if (line_len < n) return false;
    return strncasecmp(line, name, n) == 0 &&
           (line_len == n || line[n] == ':' || isspace((unsigned char)line[n]));
}

static void handle_connection(int fd) {
    struct timeval timeout = {10, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

    MesaString data;
    mesa_string_init(&data);
    const char *header_end = NULL;
    for (;;) {
        const char *pos =
            find_bytes(data.data ? data.data : "", data.len, "\r\n\r\n", 4);
        if (pos) {
            header_end = pos;
            break;
        }
        if (data.len > MAX_HEADER_BYTES) {
            send_text(fd, 431, "Request Header Fields Too Large", "headers too large");
            mesa_string_free(&data);
            close(fd);
            return;
        }
        char chunk[4096];
        ssize_t n = recv(fd, chunk, sizeof(chunk), 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            mesa_string_free(&data);
            close(fd);
            return;
        }
        mesa_string_append_n(&data, chunk, (size_t)n);
    }

    if (!data.data) {
        /* Defensive: the delimiter cannot be found in an empty buffer. */
        mesa_string_free(&data);
        close(fd);
        return;
    }
    size_t header_len = (size_t)(header_end - data.data);
    char *header_text = malloc(header_len + 1);
    if (!header_text) abort();
    memcpy(header_text, data.data ? data.data : "", header_len);
    header_text[header_len] = '\0';

    char *request_line = header_text;
    char *line_end = strstr(request_line, "\r\n");
    if (line_end) *line_end = '\0';
    char *sp1 = strchr(request_line, ' ');
    char *method = request_line;
    char *raw_path = sp1 ? sp1 + 1 : "";
    char *sp2 = strchr(raw_path, ' ');
    if (sp1) *sp1 = '\0';
    if (sp2) *sp2 = '\0';
    if (!sp1 || method[0] == '\0' || raw_path[0] == '\0') {
        send_text(fd, 400, "Bad Request", "malformed request line");
        free(header_text);
        mesa_string_free(&data);
        close(fd);
        return;
    }
    char *query = strchr(raw_path, '?');
    if (query) *query = '\0';

    size_t content_length = 0;
    char *cursor = line_end ? line_end + 2 : NULL;
    while (cursor && *cursor) {
        char *end = strstr(cursor, "\r\n");
        size_t len = end ? (size_t)(end - cursor) : strlen(cursor);
        if (header_name_is(cursor, len, "content-length")) {
            const char *value = cursor + strlen("content-length");
            while (*value == ':' || *value == ' ' || *value == '\t') value++;
            char *parse_end = NULL;
            unsigned long long parsed = strtoull(value, &parse_end, 10);
            if (parse_end != value) content_length = (size_t)parsed;
        }
        if (!end) break;
        cursor = end + 2;
    }
    if (content_length > MAX_BODY_BYTES) {
        send_text(fd, 413, "Payload Too Large", "request body too large");
        free(header_text);
        mesa_string_free(&data);
        close(fd);
        return;
    }

    size_t body_start = header_len + 4;
    while (data.len < body_start + content_length) {
        char chunk[4096];
        ssize_t n = recv(fd, chunk, sizeof(chunk), 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            break;
        }
        mesa_string_append_n(&data, chunk, (size_t)n);
    }
    if (data.len < body_start + content_length) {
        send_text(fd, 400, "Bad Request", "incomplete request body");
        free(header_text);
        mesa_string_free(&data);
        close(fd);
        return;
    }
    char *body = malloc(content_length + 1);
    if (!body) abort();
    memcpy(body, data.data + body_start, content_length);
    body[content_length] = '\0';
    if (!mesa_utf8_valid(body, content_length) ||
        memchr(body, '\0', content_length) != NULL) {
        send_text(fd, 400, "Bad Request", "request body must be UTF-8");
        free(body);
        free(header_text);
        mesa_string_free(&data);
        close(fd);
        return;
    }

    if (strcmp(method, "GET") == 0 && strcmp(raw_path, "/") == 0) {
        send_text(fd, 200, "OK", ROOT_TEXT);
    } else if (strcmp(method, "GET") == 0 &&
               strcmp(raw_path, "/api/health") == 0) {
        send_text(fd, 200, "OK", "ok");
    } else if (strcmp(method, "GET") == 0 &&
               strcmp(raw_path, "/api/ui") == 0) {
        char *summary = mesa_ui_summary();
        send_text(fd, 200, "OK", summary);
        free(summary);
    } else if (strcmp(method, "POST") == 0 &&
               strcmp(raw_path, "/api/run") == 0) {
        MesaReport report = mesa_execute(body);
        MesaString response;
        mesa_string_init(&response);
        mesa_string_append(&response, report.output ? report.output : "");
        const char *status = "ok";
        if (report.error.message) {
            char *rendered = mesa_error_render(&report.error);
            if (response.len) mesa_string_append_char(&response, '\n');
            mesa_string_append(&response, rendered);
            free(rendered);
            status = "error";
        }
        send_response(fd, 200, "OK", "text/plain; charset=utf-8", status,
                      response.data ? response.data : "", response.len);
        mesa_string_free(&response);
        mesa_report_free(&report);
    } else if (strcmp(method, "POST") == 0 &&
               strcmp(raw_path, "/api/grid") == 0) {
        MesaReport report = mesa_execute(body);
        char *json = grid_json(&report);
        send_response(fd, 200, "OK", "application/json; charset=utf-8", NULL,
                      json, strlen(json));
        free(json);
        mesa_report_free(&report);
    } else if (strcmp(method, "GET") == 0 &&
               strcmp(raw_path, "/api/grid") == 0) {
        send_text(fd, 405, "Method Not Allowed",
                  "use POST /api/grid with Mesa source");
    } else {
        send_text(fd, 404, "Not Found", "not found");
    }

    free(body);
    free(header_text);
    mesa_string_free(&data);
    close(fd);
}

typedef struct Connection {
    int fd;
} Connection;

static void *connection_thread(void *arg) {
    Connection *connection = arg;
    int fd = connection->fd;
    free(connection);
    handle_connection(fd);
    return NULL;
}

static bool parse_port(const char *text, int *out) {
    if (!text || !*text) return false;
    for (const char *p = text; *p; p++) {
        if (*p < '0' || *p > '9') return false;
    }
    char *end = NULL;
    errno = 0;
    unsigned long value = strtoul(text, &end, 10);
    if (errno != 0 || !end || *end != '\0' || value > 65535) return false;
    *out = (int)value;
    return true;
}

int mesa_server_serve(const char *port_arg) {
    mesa_runtime_init();
    const char *port_text = port_arg;
    if (!port_text) port_text = getenv("MESA_PORT");
    if (!port_text) port_text = "8129";
    int port = 0;
    if (!parse_port(port_text, &port)) {
        fprintf(stderr, "Mesa error [line 1]: invalid port `%s`\n", port_text);
        return 1;
    }

    signal(SIGPIPE, SIG_IGN);
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener < 0) {
        fprintf(stderr, "Mesa error [line 1]: cannot bind 127.0.0.1:%d: %s\n",
                port, strerror(errno));
        return 1;
    }
    int yes = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)port);
    addr.sin_addr.s_addr = htonl(0x7f000001u);
    if (bind(listener, (struct sockaddr *)&addr, sizeof(addr)) != 0 ||
        listen(listener, 64) != 0) {
        fprintf(stderr, "Mesa error [line 1]: cannot bind 127.0.0.1:%d: %s\n",
                port, strerror(errno));
        close(listener);
        return 1;
    }
    printf("Mesa Sheet سرور http://127.0.0.1:%d پر سن رہا ہے\n", port);
    fflush(stdout);
    for (;;) {
        int fd = accept(listener, NULL, NULL);
        if (fd < 0) {
            if (errno == EINTR) continue;
            fprintf(stderr, "Mesa server: accept failed: %s\n", strerror(errno));
            continue;
        }
        Connection *connection = malloc(sizeof(*connection));
        if (!connection) {
            close(fd);
            continue;
        }
        connection->fd = fd;
        pthread_t thread;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        if (pthread_create(&thread, &attr, connection_thread, connection) != 0) {
            free(connection);
            close(fd);
        }
        pthread_attr_destroy(&attr);
    }
}
