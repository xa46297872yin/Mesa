#ifndef MESA_H
#define MESA_H

#include <stdbool.h>
#include <stddef.h>

/* -------------------------------------------------------------------------
 * Public C API shared by the CLI, the terminal UI, the HTTP server and the
 * double-clickable macOS app.  All of these consumers are written in C.
 * ------------------------------------------------------------------------- */

typedef struct MesaString {
    char *data;
    size_t len;
    size_t cap;
} MesaString;

void mesa_string_init(MesaString *s);
void mesa_string_free(MesaString *s);
void mesa_string_reserve(MesaString *s, size_t extra);
void mesa_string_append_n(MesaString *s, const char *bytes, size_t len);
void mesa_string_append(MesaString *s, const char *text);
void mesa_string_append_char(MesaString *s, char c);
void mesa_string_append_codepoint(MesaString *s, unsigned int cp);
void mesa_string_appendf(MesaString *s, const char *fmt, ...);
char *mesa_string_take(MesaString *s);

typedef struct MesaError {
    size_t line;
    char *message;
} MesaError;

typedef enum MesaValueKind {
    MESA_EMPTY = 0,
    MESA_NUMBER,
    MESA_TEXT,
    MESA_BOOL
} MesaValueKind;

typedef struct MesaValue {
    MesaValueKind kind;
    double number;
    char *text;
    bool boolean;
} MesaValue;

typedef enum MesaBinaryOp {
    MESA_OP_ADD = 0,
    MESA_OP_SUB,
    MESA_OP_MUL,
    MESA_OP_DIV,
    MESA_OP_MOD,
    MESA_OP_EQ,
    MESA_OP_NE,
    MESA_OP_LT,
    MESA_OP_LE,
    MESA_OP_GT,
    MESA_OP_GE
} MesaBinaryOp;

typedef struct MesaCellView {
    char *name;
    char *source;
    char *display;
    bool formula;
} MesaCellView;

typedef struct MesaShowView {
    char *name;
    char *display;
} MesaShowView;

typedef struct MesaReport {
    char *output;
    MesaError error;          /* error.message == NULL when execution succeeded */
    MesaCellView *cells;
    size_t cell_count;
    MesaShowView *shows;
    size_t show_count;
} MesaReport;

typedef struct MesaExample {
    const char *file;
    const char *title;
    const char *source;
} MesaExample;

extern const MesaExample MESA_EXAMPLES[4];
extern const size_t MESA_EXAMPLE_COUNT;

/* Locale + one-time runtime setup.  Safe to call repeatedly. */
void mesa_runtime_init(void);

/* Parse, evaluate and collect one complete source string.  Ownership of every
 * string in the returned report passes to the caller; use mesa_report_free. */
MesaReport mesa_execute(const char *source);
void mesa_report_free(MesaReport *report);
void mesa_error_free(MesaError *error);
char *mesa_error_render(const MesaError *error);

char *mesa_format_number(double number);
const char *mesa_bool_word(bool value);
bool mesa_is_literal_number(const char *text);

/* UTF-8 helpers. */
bool mesa_utf8_valid(const char *bytes, size_t len);
size_t mesa_utf8_codepoint_count(const char *bytes, size_t len);

/* File IO shared by the language builtins and the CLI. */
bool mesa_read_text_file(const char *path, char **out_text, size_t *out_len,
                         char **out_error);
bool mesa_write_file(const char *path, const char *bytes, size_t len,
                     char **out_error);

/* Terminal UI (界面/源代码/tui.c).  A negative width/height means "use the terminal";
 * explicit numeric values are clamped exactly like --width/--height.
 * force_ansi emits 24-bit colour even when stdout is a pipe (mesa ui --ansi). */
int mesa_tui_dump(int width, int height);
int mesa_tui_interactive(int width, int height, bool force_ansi);
char *mesa_ui_summary(void);

/* HTTP API (解释器/源代码/server.c).  port_arg may be NULL. */
int mesa_server_serve(const char *port_arg);

#endif
