#include "mesa.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(void) {
    puts("Mesa — اردو عام مقصد پروگرامنگ زبان (.mesa)");
    puts("");
    puts("USAGE:");
    puts("  mesa ui [--dump] [--ansi] [--width N] [--height N]");
    puts("                         ٹرمینل انٹرفیس کھولیں (--ansi = forced 24-bit colour)");
    puts("  mesa run <file.mesa>   execute a worksheet file");
    puts("  mesa eval '<source>'   execute inline source");
    puts("  mesa serve [port]      API server on 127.0.0.1:8129");
    puts("  mesa help              show this help");
    puts("");
    puts("رکھو/بدلو، اگر/ورنہ، جبکہ، فنکشن/واپس، پڑھو/لکھو، دکھائیں، گرڈ، خلیے A1-H99۔");
    puts("ٹرمینل کمانڈز: چلائیں · مثال N · ترمیم · صاف · مدد · اختتام");
    puts("Double-click the Mesa.app bundle for the native macOS window.");
}

static int print_report(const MesaReport *report) {
    if (report->output && report->output[0]) {
        printf("%s\n", report->output);
    }
    if (report->error.message) {
        char *rendered = mesa_error_render(&report->error);
        fprintf(stderr, "%s\n", rendered);
        free(rendered);
        return 1;
    }
    return 0;
}

static int run_source(const char *source) {
    MesaReport report = mesa_execute(source);
    int code = print_report(&report);
    mesa_report_free(&report);
    return code;
}

static int run_file(const char *path) {
    char *source = NULL;
    size_t len = 0;
    char *io_error = NULL;
    if (!mesa_read_text_file(path, &source, &len, &io_error)) {
        MesaError error = {0};
        error.line = 1;
        MesaString message;
        mesa_string_init(&message);
        mesa_string_appendf(&message, "`%s` پڑھی نہیں جا سکی: %s", path,
                            io_error ? io_error : "I/O error");
        error.message = mesa_string_take(&message);
        char *rendered = mesa_error_render(&error);
        fprintf(stderr, "%s\n", rendered);
        free(rendered);
        free(io_error);
        return 1;
    }
    (void)len;
    free(io_error);
    int code = run_source(source);
    free(source);
    return code;
}

static bool parse_size(const char *text, int *out) {
    if (!text || !*text) return false;
    for (const char *p = text; *p; p++) {
        if (*p < '0' || *p > '9') return false;
    }
    errno = 0;
    char *end = NULL;
    unsigned long long value = strtoull(text, &end, 10);
    if (errno != 0 || !end || *end != '\0' || value > (unsigned long long)INT_MAX) {
        return false;
    }
    *out = (int)value;
    return true;
}

/* Returns 0 on success and fills dump_width/dump_height (-1 = unspecified).
 * On invalid input returns -1 after printing an error. */
static int parse_ui_options(int argc, char **argv, bool *dump, bool *ansi,
                            int *width, int *height) {
    *dump = false;
    *ansi = false;
    *width = -1;
    *height = -1;
    for (int i = 0; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "--dump") == 0) {
            *dump = true;
            continue;
        }
        if (strcmp(arg, "--ansi") == 0) {
            *ansi = true;
            continue;
        }
        if (strncmp(arg, "--width=", 8) == 0) {
            int value = 0;
            if (!parse_size(arg + 8, &value)) {
                fprintf(stderr, "Mesa error [line 1]: invalid width `%s`\n",
                        arg + 8);
                return -1;
            }
            *width = value;
            continue;
        }
        if (strncmp(arg, "--height=", 9) == 0) {
            int value = 0;
            if (!parse_size(arg + 9, &value)) {
                fprintf(stderr, "Mesa error [line 1]: invalid height `%s`\n",
                        arg + 9);
                return -1;
            }
            *height = value;
            continue;
        }
        if (strcmp(arg, "--width") == 0 || strcmp(arg, "--height") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "Mesa error [line 1]: %s needs a value\n", arg);
                return -1;
            }
            int value = 0;
            if (!parse_size(argv[++i], &value)) {
                fprintf(stderr, "Mesa error [line 1]: invalid value `%s` for %s\n",
                        argv[i], arg);
                return -1;
            }
            if (strcmp(arg, "--width") == 0) {
                *width = value;
            } else {
                *height = value;
            }
            continue;
        }
        fprintf(stderr, "Mesa error [line 1]: unknown ui option `%s`\n", arg);
        return -1;
    }
    return 0;
}

int main(int argc, char **argv) {
    mesa_runtime_init();
    if (argc == 2 &&
        (strcmp(argv[1], "help") == 0 || strcmp(argv[1], "-h") == 0 ||
         strcmp(argv[1], "--help") == 0)) {
        usage();
        return 0;
    }
    if (argc == 1) {
        return mesa_tui_interactive(-1, -1, false);
    }
    if (strcmp(argv[1], "ui") == 0) {
        bool dump = false;
        bool ansi = false;
        int width = -1, height = -1;
        if (parse_ui_options(argc - 2, argv + 2, &dump, &ansi, &width,
                             &height) != 0) {
            usage();
            return 1;
        }
        if (dump) {
            return mesa_tui_dump(width, height);
        }
        return mesa_tui_interactive(width, height, ansi);
    }
    if (strcmp(argv[1], "serve") == 0 && (argc == 2 || argc == 3)) {
        int code = mesa_server_serve(argc == 3 ? argv[2] : NULL);
        if (code != 0) return code;
        return 0;
    }
    if (strcmp(argv[1], "run") == 0 && argc == 3) {
        return run_file(argv[2]);
    }
    if (strcmp(argv[1], "eval") == 0 && argc == 3) {
        return run_source(argv[2]);
    }
    usage();
    return 1;
}
