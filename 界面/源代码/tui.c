#define _POSIX_C_SOURCE 200809L

#include "mesa.h"

#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

/* =========================================================================
 * Palette and styles
 * ====================================================================== */

typedef struct Rgb {
    unsigned char r, g, b;
} Rgb;

typedef struct Style {
    bool fg_set;
    bool bg_set;
    Rgb fg;
    Rgb bg;
    bool bold;
    bool dim;
    bool reverse;
} Style;

static const Rgb PAL_BG = {0x0b, 0x0f, 0x14};
static const Rgb PAL_PANEL = {0x14, 0x1b, 0x23};
static const Rgb PAL_PANEL2 = {0x10, 0x17, 0x1e};
static const Rgb PAL_CHROME = {0x17, 0x1f, 0x28};
static const Rgb PAL_LINE = {0x26, 0x32, 0x3f};
static const Rgb PAL_SOFT = {0x1d, 0x27, 0x31};
static const Rgb PAL_TEXT = {0xd9, 0xe3, 0xee};
static const Rgb PAL_MUTED = {0x7f, 0x8f, 0xa2};
static const Rgb PAL_FAINT = {0x5d, 0x6c, 0x7e};
static const Rgb PAL_BLUE = {0x5a, 0xa2, 0xff};
static const Rgb PAL_ORANGE = {0xff, 0x8a, 0x3d};
static const Rgb PAL_GREEN = {0x4a, 0xde, 0x80};
static const Rgb PAL_RED = {0xff, 0x6f, 0x6f};

static Style style_fg(Rgb color) {
    Style s = {0};
    s.fg_set = true;
    s.fg = color;
    return s;
}

static Style style_bg(Style s, Rgb color) {
    s.bg_set = true;
    s.bg = color;
    return s;
}

static Style style_bold(Style s) {
    s.bold = true;
    return s;
}

static Style style_dim(Style s) {
    s.dim = true;
    return s;
}

static Style style_reverse(Style s) {
    s.reverse = true;
    return s;
}

static bool rgb_eq(Rgb a, Rgb b) {
    return a.r == b.r && a.g == b.g && a.b == b.b;
}

static bool style_eq(Style a, Style b) {
    if (a.fg_set != b.fg_set || a.bg_set != b.bg_set || a.bold != b.bold ||
        a.dim != b.dim || a.reverse != b.reverse) {
        return false;
    }
    if (a.fg_set && !rgb_eq(a.fg, b.fg)) return false;
    if (a.bg_set && !rgb_eq(a.bg, b.bg)) return false;
    return true;
}

static void sgr_append(MesaString *out, Style style) {
    mesa_string_append(out, "\x1b[0");
    if (style.bold) mesa_string_append(out, ";1");
    if (style.dim) mesa_string_append(out, ";2");
    if (style.reverse) mesa_string_append(out, ";7");
    if (style.fg_set) {
        mesa_string_appendf(out, ";38;2;%u;%u;%u", style.fg.r, style.fg.g,
                            style.fg.b);
    }
    if (style.bg_set) {
        mesa_string_appendf(out, ";48;2;%u;%u;%u", style.bg.r, style.bg.g,
                            style.bg.b);
    }
    mesa_string_append(out, "m");
}

/* =========================================================================
 * UI document: 14 directly constructed components, no external layout files
 * ====================================================================== */

typedef enum Kind {
    K_WINDOW, K_TABS, K_EXAMPLES, K_EDITOR, K_GRID, K_RESULTS,
    K_OUTPUT, K_HELP, K_STATUS, K_BUTTON, K_LABEL
} Kind;

typedef struct Node {
    Kind kind;
    const char *title;
    const char *detail;
    const char *address;
    const char *hint;
    const char *items;
    const char *views;
    const char *active;
    const char *view;
    const char *when;
    const char *x;
    const char *y;
    const char *w;
    const char *h;
    const char *label;
    const char *action;
    const char *tone;
    bool primary;
} Node;

static const Node UI_NODES[] = {
    {.kind = K_WINDOW, .title = "میسا شیٹ", .address = "mesa://شیٹ",
     .hint = "ٹرمینل · ANSI", .x = "0", .y = "0", .w = "100%", .h = "2"},
    {.kind = K_TABS,
     .items = "budget.mesa|grades.mesa|chain.mesa|cycle.mesa",
     .views = "شیٹ|نتائج", .active = "budget.mesa", .view = "شیٹ",
     .x = "0", .y = "2", .w = "100%", .h = "1"},
    {.kind = K_EXAMPLES, .title = "ورک شیٹس", .detail = "4 شیٹس",
     .x = "0", .y = "3", .w = "20%", .h = "calc(100% - 13)"},
    {.kind = K_EDITOR, .title = "فارمولا ایڈیٹر",
     .detail = "قابلِ ترمیم ماخذ", .x = "20%", .y = "3", .w = "34%",
     .h = "calc(100% - 13)"},
    {.kind = K_GRID, .title = "میسا شیٹ",
     .detail = "A–H · گرڈ · قطاریں 1–99", .x = "54%", .y = "3", .w = "46%",
     .h = "calc(100% - 20)"},
    {.kind = K_RESULTS, .title = "نتائج",
     .detail = "دکھائیں + گرڈ ٹریس", .x = "54%", .y = "calc(100% - 17)",
     .w = "46%", .h = "7"},
    {.kind = K_OUTPUT, .title = "اخراج", .detail = "stdout · utf-8",
     .x = "0", .y = "calc(100% - 10)", .w = "54%", .h = "6"},
    {.kind = K_HELP, .title = "مدد", .detail = "کمانڈز", .x = "54%",
     .y = "calc(100% - 10)", .w = "46%", .h = "6"},
    {.kind = K_STATUS, .title = "حالت", .x = "0", .y = "calc(100% - 4)",
     .w = "100%", .h = "4"},
    {.kind = K_BUTTON, .label = "چلائیں", .action = "چلائیں", .hint = "↵",
     .primary = true, .x = "2", .y = "calc(100% - 2)", .w = "10", .h = "1"},
    {.kind = K_BUTTON, .label = "ترمیم", .action = "ترمیم", .x = "14",
     .y = "calc(100% - 2)", .w = "9", .h = "1"},
    {.kind = K_BUTTON, .label = "مدد", .action = "مدد", .x = "25",
     .y = "calc(100% - 2)", .w = "7", .h = "1"},
    {.kind = K_BUTTON, .label = "اختتام", .action = "اختتام", .x = "34",
     .y = "calc(100% - 2)", .w = "11", .h = "1"},
    {.kind = K_BUTTON, .label = "صاف", .action = "صاف", .x = "47",
     .y = "calc(100% - 2)", .w = "7", .h = "1"},
};

#define UI_NODE_COUNT (sizeof(UI_NODES) / sizeof(UI_NODES[0]))

static const char *kind_label(Kind kind) {
    switch (kind) {
        case K_WINDOW: return "window";
        case K_TABS: return "tabs";
        case K_EXAMPLES: return "examples";
        case K_EDITOR: return "editor";
        case K_GRID: return "grid";
        case K_RESULTS: return "results";
        case K_OUTPUT: return "output";
        case K_HELP: return "help";
        case K_STATUS: return "status";
        case K_BUTTON: return "button";
        case K_LABEL: return "label";
    }
    return "unknown";
}

static const Node *find_node(Kind kind) {
    for (size_t i = 0; i < UI_NODE_COUNT; i++) {
        if (UI_NODES[i].kind == kind) return &UI_NODES[i];
    }
    return NULL;
}

static const char *node_text(const Node *node, const char *fallback) {
    return node && node->title ? node->title : fallback;
}

static const char *node_detail(const Node *node) {
    return node && node->detail ? node->detail : "";
}

static const char *node_title(const Node *node) {
    if (node->title && node->title[0]) return node->title;
    if (node->label && node->label[0]) return node->label;
    return "";
}

char *mesa_ui_summary(void) {
    MesaString out;
    mesa_string_init(&out);
    mesa_string_append(&out, "Mesa terminal UI summary\n");
    mesa_string_append(&out, "frame: 100x32 terminal cells\n");
    mesa_string_append(&out,
                       "rendering: ANSI terminal cells; Unicode box drawing; 24-bit colour\n");
    mesa_string_appendf(&out, "components: %zu\n", UI_NODE_COUNT);
    for (size_t i = 0; i < UI_NODE_COUNT; i++) {
        const Node *node = &UI_NODES[i];
        mesa_string_appendf(&out, "- %-8s title=\"%s\" x=%s y=%s w=%s h=%s",
                            kind_label(node->kind), node_title(node), node->x,
                            node->y, node->w, node->h);
        switch (node->kind) {
            case K_WINDOW:
                mesa_string_appendf(&out, " address=\"%s\" hint=\"%s\"",
                                    node->address, node->hint);
                break;
            case K_TABS:
                mesa_string_appendf(
                    &out, " examples=\"%s\" views=\"%s\" active=\"%s\" view=\"%s\"",
                    node->items, node->views, node->active, node->view);
                break;
            case K_BUTTON:
                mesa_string_appendf(&out, " action=\"%s\" hint=\"%s\" primary=%s",
                                    node->action, node->hint ? node->hint : "",
                                    node->primary ? "true" : "false");
                break;
            case K_LABEL:
                if (node->tone && node->tone[0]) {
                    mesa_string_appendf(&out, " tone=\"%s\"", node->tone);
                }
                break;
            default:
                if (node->detail && node->detail[0]) {
                    mesa_string_appendf(&out, " detail=\"%s\"", node->detail);
                }
                break;
        }
        mesa_string_append_char(&out, '\n');
    }
    mesa_string_append(&out, "views: شیٹ|نتائج\n");
    mesa_string_append(&out, "buttons: چلائیں, ترمیم, مدد, اختتام, صاف\n");
    mesa_string_append(&out, "examples: budget.mesa, grades.mesa, chain.mesa, cycle.mesa\n");
    mesa_string_append(&out, "palette: 13 truecolor theme entries\n");
    return mesa_string_take(&out);
}

/* =========================================================================
 * Terminal-cell layout: numbers, percentages, and calc(100% - N)
 * ====================================================================== */

typedef struct Calc {
    const char *text;
    size_t pos;
    size_t len;
    double base;
} Calc;

static void calc_skip(Calc *c) {
    while (c->pos < c->len && (c->text[c->pos] == ' ' ||
                               c->text[c->pos] == '\t' ||
                               c->text[c->pos] == '\n' ||
                               c->text[c->pos] == '\r')) {
        c->pos++;
    }
}

static char calc_peek(Calc *c) {
    calc_skip(c);
    return c->pos < c->len ? c->text[c->pos] : '\0';
}

static double calc_expr(Calc *c);

static double calc_factor(Calc *c) {
    char ch = calc_peek(c);
    if (ch == '-') {
        c->pos++;
        return -calc_factor(c);
    }
    if (ch == '+') {
        c->pos++;
        return calc_factor(c);
    }
    if (ch == '(') {
        c->pos++;
        double value = calc_expr(c);
        if (calc_peek(c) == ')') c->pos++;
        return value;
    }
    if ((ch >= '0' && ch <= '9') || ch == '.') {
        size_t start = c->pos;
        while (c->pos < c->len &&
               ((c->text[c->pos] >= '0' && c->text[c->pos] <= '9') ||
                c->text[c->pos] == '.')) {
            c->pos++;
        }
        char buffer[64];
        size_t n = c->pos - start;
        if (n >= sizeof(buffer)) n = sizeof(buffer) - 1;
        memcpy(buffer, c->text + start, n);
        buffer[n] = '\0';
        double value = strtod(buffer, NULL);
        char next = calc_peek(c);
        if (next == '%') {
            c->pos++;
            value = value / 100.0 * c->base;
        } else if (next == 'p') {
            c->pos++;
            if (calc_peek(c) == 'x') c->pos++;
        }
        return value;
    }
    return 0.0;
}

static double calc_term(Calc *c) {
    double value = calc_factor(c);
    for (;;) {
        char op = calc_peek(c);
        if (op == '*') {
            c->pos++;
            value *= calc_factor(c);
        } else if (op == '/') {
            c->pos++;
            double divisor = calc_factor(c);
            value = divisor == 0.0 ? 0.0 : value / divisor;
        } else {
            return value;
        }
    }
}

static double calc_expr(Calc *c) {
    double value = calc_term(c);
    for (;;) {
        char op = calc_peek(c);
        if (op == '+') {
            c->pos++;
            value += calc_term(c);
        } else if (op == '-') {
            c->pos++;
            value -= calc_term(c);
        } else {
            return value;
        }
    }
}

static char *slice_dup(const char *text, size_t len) {
    char *copy = malloc(len + 1);
    if (!copy) abort();
    memcpy(copy, text, len);
    copy[len] = '\0';
    return copy;
}

static int terminal_length(const char *raw, int base) {
    size_t len = strlen(raw);
    size_t start = 0, end = len;
    while (start < end && (raw[start] == ' ' || raw[start] == '\t' ||
                           raw[start] == '\n' || raw[start] == '\r')) start++;
    while (end > start && (raw[end - 1] == ' ' || raw[end - 1] == '\t' ||
                           raw[end - 1] == '\n' || raw[end - 1] == '\r')) end--;
    if (start == end) return 0;
    double value = 0.0;
    char *text = slice_dup(raw + start, end - start);
    size_t n = strlen(text);
    if (n >= 6 && strncmp(text, "calc(", 5) == 0 && text[n - 1] == ')') {
        char *inner = slice_dup(text + 5, n - 6);
        Calc calc = {inner, 0, strlen(inner), (double)base};
        value = calc_expr(&calc);
        free(inner);
    } else if (n > 0 && text[n - 1] == '%') {
        text[n - 1] = '\0';
        value = strtod(text, NULL) / 100.0 * (double)base;
    } else if (n >= 2 && text[n - 2] == 'p' && text[n - 1] == 'x') {
        text[n - 2] = '\0';
        value = strtod(text, NULL);
    } else {
        value = strtod(text, NULL);
    }
    free(text);
    if (value < 0) value = 0;
    return (int)round(value);
}

typedef struct Rect {
    int x, y, w, h;
} Rect;

static Rect rect_inner(Rect r) {
    Rect inner = {r.x + 1, r.y + 1, r.w - 2, r.h - 2};
    return inner;
}

static bool rect_clip(Rect r, int width, int height, Rect *out) {
    int x0 = r.x < 0 ? 0 : r.x;
    int y0 = r.y < 0 ? 0 : r.y;
    int x1 = r.x + r.w > width ? width : r.x + r.w;
    int y1 = r.y + r.h > height ? height : r.y + r.h;
    if (x1 <= x0 || y1 <= y0) return false;
    out->x = x0;
    out->y = y0;
    out->w = x1 - x0;
    out->h = y1 - y0;
    return true;
}

static bool node_rect(const Node *node, int width, int height, Rect *out) {
    int x = terminal_length(node->x, width);
    int y = terminal_length(node->y, height);
    int w = terminal_length(node->w, width);
    int h = terminal_length(node->h, height);
    if (w <= 0 || h <= 0) return false;
    Rect r = {x, y, w, h};
    return rect_clip(r, width, height, out);
}

/* =========================================================================
 * Character-cell screen, rendered as ANSI or plain text
 * ====================================================================== */

typedef struct Screen {
    int width;
    int height;
    uint32_t *cells;
    Style *styles;
} Screen;

static void screen_init(Screen *s, int width, int height, Style base) {
    s->width = width;
    s->height = height;
    size_t count = width > 0 && height > 0 ? (size_t)width * (size_t)height : 0;
    s->cells = count ? malloc(count * sizeof(*s->cells)) : NULL;
    s->styles = count ? malloc(count * sizeof(*s->styles)) : NULL;
    if (count && (!s->cells || !s->styles)) abort();
    for (size_t i = 0; i < count; i++) {
        s->cells[i] = ' ';
        s->styles[i] = base;
    }
}

static void screen_free(Screen *s) {
    free(s->cells);
    free(s->styles);
    s->cells = NULL;
    s->styles = NULL;
    s->width = 0;
    s->height = 0;
}

static void screen_put(Screen *s, int x, int y, uint32_t cp, Style style) {
    if (x < 0 || y < 0 || x >= s->width || y >= s->height) return;
    size_t index = (size_t)y * (size_t)s->width + (size_t)x;
    s->cells[index] = cp;
    s->styles[index] = style;
}

static size_t decode_one(const char *text, uint32_t *cp) {
    const unsigned char *p = (const unsigned char *)text;
    if (p[0] < 0x80) {
        *cp = p[0];
        return 1;
    }
    size_t need;
    uint32_t value;
    if ((p[0] & 0xe0) == 0xc0) {
        need = 2;
        value = p[0] & 0x1f;
    } else if ((p[0] & 0xf0) == 0xe0) {
        need = 3;
        value = p[0] & 0x0f;
    } else if ((p[0] & 0xf8) == 0xf0) {
        need = 4;
        value = p[0] & 0x07;
    } else {
        *cp = 0xfffd;
        return 1;
    }
    for (size_t i = 1; i < need; i++) {
        if ((p[i] & 0xc0) != 0x80) {
            *cp = 0xfffd;
            return 1;
        }
        value = (value << 6) | (p[i] & 0x3f);
    }
    *cp = value;
    return need;
}

static void screen_write(Screen *s, int x, int y, const char *text, Style style) {
    if (!text) return;
    int offset = 0;
    while (*text) {
        uint32_t cp;
        size_t n = decode_one(text, &cp);
        screen_put(s, x + offset, y, cp, style);
        text += n;
        offset++;
    }
}

static void screen_fill(Screen *s, Rect rect, Style style) {
    for (int y = rect.y; y < rect.y + rect.h; y++) {
        for (int x = rect.x; x < rect.x + rect.w; x++) {
            screen_put(s, x, y, ' ', style);
        }
    }
}

static int text_width(const char *text) {
    int count = 0;
    while (text && *text) {
        uint32_t cp;
        size_t n = decode_one(text, &cp);
        text += n;
        count++;
    }
    return count;
}

static char *truncate_text(const char *text, int width) {
    if (width <= 0) return slice_dup("", 0);
    if (text_width(text) <= width) return slice_dup(text, strlen(text));
    if (width == 1) return slice_dup("…", strlen("…"));
    MesaString out;
    mesa_string_init(&out);
    int remaining = width - 1;
    const char *p = text;
    while (*p && remaining > 0) {
        uint32_t cp;
        size_t n = decode_one(p, &cp);
        mesa_string_append_n(&out, p, n);
        p += n;
        remaining--;
    }
    mesa_string_append(&out, "…");
    return mesa_string_take(&out);
}

static bool is_rtl(const char *text) {
    if (!text) return false;
    while (*text) {
        uint32_t cp;
        size_t n = decode_one(text, &cp);
        text += n;
        if ((cp >= 0x0600 && cp <= 0x06ff) ||
            (cp >= 0x0750 && cp <= 0x077f) ||
            (cp >= 0x08a0 && cp <= 0x08ff) ||
            (cp >= 0xfb50 && cp <= 0xfdff) ||
            (cp >= 0xfe70 && cp <= 0xfeff)) {
            return true;
        }
    }
    return false;
}

static void write_right(Screen *s, int x, int y, int width, const char *text,
                        Style style) {
    char *fitted = truncate_text(text, width);
    int start = x + width - text_width(fitted);
    screen_write(s, start > x ? start : x, y, fitted, style);
    free(fitted);
}

static void write_centered(Screen *s, int x, int y, int width,
                           const char *text, Style style) {
    char *fitted = truncate_text(text, width);
    int start = x + (width - text_width(fitted)) / 2;
    screen_write(s, start > x ? start : x, y, fitted, style);
    free(fitted);
}

static void write_label(Screen *s, int x, int y, int width, const char *text,
                        Style style) {
    if (is_rtl(text)) {
        write_right(s, x, y, width, text, style);
    } else {
        char *fitted = truncate_text(text, width);
        screen_write(s, x, y, fitted, style);
        free(fitted);
    }
}

static void screen_row_text(const Screen *s, int y, MesaString *out) {
    for (int x = 0; x < s->width; x++) {
        size_t index = (size_t)y * (size_t)s->width + (size_t)x;
        mesa_string_append_codepoint(out, s->cells[index]);
    }
    while (out->len > 0 &&
           (out->data[out->len - 1] == ' ' || out->data[out->len - 1] == '\t' ||
            out->data[out->len - 1] == '\r' || out->data[out->len - 1] == '\n')) {
        out->data[--out->len] = '\0';
    }
}

static char *screen_to_plain(const Screen *s) {
    MesaString out;
    mesa_string_init(&out);
    for (int y = 0; y < s->height; y++) {
        if (y) mesa_string_append_char(&out, '\n');
        screen_row_text(s, y, &out);
    }
    return mesa_string_take(&out);
}

static char *screen_to_ansi(const Screen *s) {
    MesaString out;
    mesa_string_init(&out);
    for (int y = 0; y < s->height; y++) {
        if (y) mesa_string_append_char(&out, '\n');
        Style current = {0};
        for (int x = 0; x < s->width; x++) {
            size_t index = (size_t)y * (size_t)s->width + (size_t)x;
            Style cell_style = s->styles[index];
            if (!style_eq(cell_style, current)) {
                sgr_append(&out, cell_style);
                current = cell_style;
            }
            mesa_string_append_codepoint(&out, s->cells[index]);
        }
        if (!style_eq(current, (Style){0})) {
            mesa_string_append(&out, "\x1b[0m");
        }
    }
    return mesa_string_take(&out);
}

static void draw_panel(Screen *s, Rect rect, const char *title, const char *meta) {
    if (rect.w < 3 || rect.h < 2) return;
    Style body = style_bg(style_fg(PAL_TEXT), PAL_PANEL);
    Style border = style_bg(style_fg(PAL_LINE), PAL_PANEL);
    screen_fill(s, rect, body);
    for (int x = rect.x + 1; x < rect.x + rect.w - 1; x++) {
        screen_put(s, x, rect.y, 0x2500, border);
        screen_put(s, x, rect.y + rect.h - 1, 0x2500, border);
    }
    for (int y = rect.y + 1; y < rect.y + rect.h - 1; y++) {
        screen_put(s, rect.x, y, 0x2502, border);
        screen_put(s, rect.x + rect.w - 1, y, 0x2502, border);
    }
    screen_put(s, rect.x, rect.y, 0x250c, border);
    screen_put(s, rect.x + rect.w - 1, rect.y, 0x2510, border);
    screen_put(s, rect.x, rect.y + rect.h - 1, 0x2514, border);
    screen_put(s, rect.x + rect.w - 1, rect.y + rect.h - 1, 0x2518, border);

    Style title_style = style_bold(style_bg(style_fg(PAL_BLUE), PAL_PANEL));
    Style meta_style = style_dim(style_bg(style_fg(PAL_FAINT), PAL_PANEL));
    int room = rect.w - 4;
    int title_start = rect.x + 2;
    int title_end = rect.x + 2;
    if (room > 2 && title && title[0]) {
        char *fitted = truncate_text(title, room);
        MesaString label;
        mesa_string_init(&label);
        mesa_string_appendf(&label, " %s ", fitted);
        free(fitted);
        title_start = is_rtl(title) ? rect.x + rect.w - 2 - text_width(label.data)
                                    : rect.x + 2;
        title_end = title_start + text_width(label.data);
        screen_write(s, title_start, rect.y, label.data, title_style);
        mesa_string_free(&label);
    }
    if (room > 4 && meta && meta[0]) {
        if (is_rtl(title ? title : "")) {
            int meta_width = title_start - (rect.x + 2) - 1;
            if (meta_width > 3 && text_width(meta) <= meta_width) {
                char *fitted = truncate_text(meta, meta_width);
                screen_write(s, rect.x + 2, rect.y, fitted, meta_style);
                free(fitted);
            }
        } else {
            int start = title_end + 2;
            int meta_width = rect.x + rect.w - 2 - start;
            if (meta_width > 3 && text_width(meta) <= meta_width) {
                write_right(s, start, rect.y, meta_width, meta, meta_style);
            }
        }
    }
}

/* =========================================================================
 * Application state and line splitting
 * ====================================================================== */

typedef enum StatusKind {
    STATUS_INFO, STATUS_OK, STATUS_ERROR
} StatusKind;

typedef struct App {
    int width;
    int height;
    char *source;
    MesaReport report;
    int example;
    const char *view;
    StatusKind status_kind;
    char *status_message;
    bool help_open;
    bool editing;
} App;

static char *status_format(const char *fmt, ...) {
    va_list ap;
    va_list copy;
    va_start(ap, fmt);
    va_copy(copy, ap);
    int need = vsnprintf(NULL, 0, fmt, copy);
    va_end(copy);
    if (need < 0) {
        va_end(ap);
        return slice_dup("", 0);
    }
    char *out = malloc((size_t)need + 1);
    if (!out) abort();
    vsnprintf(out, (size_t)need + 1, fmt, ap);
    va_end(ap);
    return out;
}

static void app_set_status(App *app, StatusKind kind, const char *fmt, ...) {
    va_list ap;
    va_list copy;
    va_start(ap, fmt);
    va_copy(copy, ap);
    int need = vsnprintf(NULL, 0, fmt, copy);
    va_end(copy);
    char *message;
    if (need < 0) {
        message = slice_dup("", 0);
    } else {
        message = malloc((size_t)need + 1);
        if (!message) abort();
        vsnprintf(message, (size_t)need + 1, fmt, ap);
    }
    va_end(ap);
    free(app->status_message);
    app->status_message = message;
    app->status_kind = kind;
}

/* Line-list semantics: split on '\n', strip a preceding '\r', and do not
 * produce a final empty line for a trailing newline. */
static char **split_lines(const char *text, size_t *out_count) {
    size_t count = 0, cap = 0;
    char **lines = NULL;
    const char *p = text ? text : "";
    size_t len = strlen(p);
    size_t i = 0;
    while (i < len) {
        size_t start = i;
        while (i < len && p[i] != '\n') i++;
        size_t end = i;
        if (i < len && p[i] == '\n') i++;
        if (end > start && p[end - 1] == '\r') end--;
        if (count == cap) {
            cap = cap ? cap * 2 : 16;
            lines = realloc(lines, cap * sizeof(*lines));
            if (!lines) abort();
        }
        lines[count++] = slice_dup(p + start, end - start);
    }
    *out_count = count;
    return lines;
}

static void free_lines(char **lines, size_t count) {
    for (size_t i = 0; i < count; i++) free(lines[i]);
    free(lines);
}

static void app_new(App *app, int width, int height) {
    memset(app, 0, sizeof(*app));
    app->width = width;
    app->height = height;
    app->source = slice_dup(MESA_EXAMPLES[0].source,
                            strlen(MESA_EXAMPLES[0].source));
    app->report = mesa_execute(app->source);
    app->example = 0;
    app->view = "شیٹ";
    app->help_open = true;
    app->status_kind = STATUS_OK;
    app->status_message =
        status_format("آمادہ · %zu خلیے · %zu نتائج",
                      app->report.cell_count, app->report.show_count);
}

static void app_free(App *app) {
    free(app->source);
    app->source = NULL;
    mesa_report_free(&app->report);
    free(app->status_message);
    app->status_message = NULL;
}

static void app_run_source(App *app) {
    mesa_report_free(&app->report);
    app->report = mesa_execute(app->source);
    if (app->report.error.message) {
        char *rendered = mesa_error_render(&app->report.error);
        app_set_status(app, STATUS_ERROR, "%s", rendered);
        free(rendered);
    } else {
        app_set_status(app, STATUS_OK, "چلایا گیا · %zu خلیے · %zu نتائج",
                       app->report.cell_count, app->report.show_count);
    }
}

static bool app_load_example(App *app, int number) {
    if (number < 1 || (size_t)number > MESA_EXAMPLE_COUNT) return false;
    size_t index = (size_t)number - 1;
    app->example = (int)index;
    free(app->source);
    app->source = slice_dup(MESA_EXAMPLES[index].source,
                            strlen(MESA_EXAMPLES[index].source));
    app_run_source(app);
    app_set_status(app, STATUS_OK, "مثال %d · %s", number,
                   MESA_EXAMPLES[index].file);
    return true;
}

static void app_clear(App *app) {
    free(app->source);
    app->source = slice_dup("", 0);
    mesa_report_free(&app->report);
    app->report = mesa_execute("");
    app_set_status(app, STATUS_OK, "ماخذ اور اخراج صاف ہو گئے");
}

/* =========================================================================
 * Component renderers
 * ====================================================================== */

static Screen app_render(App *app);
static const MesaCellView *find_cell(const App *app, const char *name) {
    for (size_t i = 0; i < app->report.cell_count; i++) {
        if (strcmp(app->report.cells[i].name, name) == 0) {
            return &app->report.cells[i];
        }
    }
    return NULL;
}

static void render_window(App *app, Screen *screen, Rect rect) {
    if (rect.h <= 0) return;
    Style chrome = style_bg(style_fg(PAL_TEXT), PAL_CHROME);
    screen_fill(screen, rect, chrome);
    screen_write(screen, rect.x + 2, rect.y, "●",
                 style_bg(style_fg(PAL_RED), PAL_CHROME));
    screen_write(screen, rect.x + 4, rect.y, "●",
                 style_bg(style_fg(PAL_ORANGE), PAL_CHROME));
    screen_write(screen, rect.x + 6, rect.y, "●",
                 style_bg(style_fg(PAL_GREEN), PAL_CHROME));
    const Node *node = find_node(K_WINDOW);
    const char *title = node_text(node, "میسا شیٹ");
    int title_width = rect.w - 9;
    if (title_width < 0) title_width = 0;
    write_right(screen, rect.x + 8, rect.y, title_width, title,
                style_bold(style_bg(style_fg(PAL_TEXT), PAL_CHROME)));
    if (rect.h >= 2) {
        MesaString address;
        mesa_string_init(&address);
        if (app->source[0] == '\0') {
            mesa_string_append(&address, "mesa://خالی");
        } else {
            mesa_string_appendf(&address, "mesa://%s",
                                MESA_EXAMPLES[app->example].file);
        }
        Rect address_rect = {rect.x, rect.y + 1, rect.w, 1};
        screen_fill(screen, address_rect,
                    style_bg(style_fg(PAL_MUTED), PAL_PANEL2));
        int room = rect.w - 4;
        if (room < 0) room = 0;
        char *fitted = truncate_text(address.data, room);
        screen_write(screen, rect.x + 2, rect.y + 1, fitted,
                     style_bg(style_fg(PAL_BLUE), PAL_PANEL2));
        free(fitted);
        mesa_string_free(&address);
        MesaString hint;
        mesa_string_init(&hint);
        mesa_string_appendf(&hint, "%s · %d×%d",
                            node_text(node, "")[0] ? node->hint : "ٹرمینل",
                            app->width, app->height);
        write_right(screen, rect.x + 2, rect.y + 1, room, hint.data,
                    style_bg(style_fg(PAL_FAINT), PAL_PANEL2));
        mesa_string_free(&hint);
    }
}

static void render_tabs(App *app, Screen *screen, Rect rect) {
    screen_fill(screen, rect, style_bg(style_fg(PAL_MUTED), PAL_PANEL2));
    int x = rect.x + 2;
    Style active = style_bold(style_bg(style_fg(PAL_BG), PAL_BLUE));
    Style idle = style_bg(style_fg(PAL_MUTED), PAL_PANEL2);
    for (size_t i = 0; i < MESA_EXAMPLE_COUNT; i++) {
        const char *file = MESA_EXAMPLES[i].file;
        if ((int)i == app->example) {
            MesaString label;
            mesa_string_init(&label);
            mesa_string_appendf(&label, " %s ", file);
            screen_write(screen, x, rect.y, label.data, active);
            x += text_width(label.data) + 2;
            mesa_string_free(&label);
        } else {
            screen_write(screen, x, rect.y, file, idle);
            x += text_width(file) + 2;
        }
    }
    const char *views[2] = {"شیٹ", "نتائج"};
    int view_x = rect.x + rect.w - 2;
    for (int i = 1; i >= 0; i--) {
        MesaString label;
        mesa_string_init(&label);
        mesa_string_appendf(&label, " %s ", views[i]);
        view_x -= text_width(label.data);
        screen_write(screen, view_x, rect.y, label.data,
                     strcmp(views[i], app->view) == 0
                         ? style_bold(style_bg(style_fg(PAL_BG), PAL_GREEN))
                         : style_bg(style_fg(PAL_FAINT), PAL_PANEL2));
        mesa_string_free(&label);
        view_x -= 1;
    }
}

static void render_examples(App *app, Screen *screen, Rect rect) {
    const Node *node = find_node(K_EXAMPLES);
    draw_panel(screen, rect, node_text(node, "ورک شیٹس"), node_detail(node));
    Rect inner = rect_inner(rect);
    if (inner.w <= 1 || inner.h <= 0) return;
    int y = inner.y;
    for (size_t i = 0; i < MESA_EXAMPLE_COUNT; i++) {
        if (y >= inner.y + inner.h) break;
        bool selected = (int)i == app->example;
        if (selected) {
            screen_write(screen, inner.x, y, "▸",
                         style_bold(style_bg(style_fg(PAL_BLUE), PAL_PANEL)));
        }
        char number[16];
        snprintf(number, sizeof(number), "%zu", i + 1);
        screen_write(screen, inner.x + 2, y, number,
                     style_bg(style_fg(selected ? PAL_ORANGE : PAL_FAINT),
                              PAL_PANEL));
        int label_width = inner.w - 5;
        if (label_width < 0) label_width = 0;
        char *label = truncate_text(MESA_EXAMPLES[i].file, label_width);
        screen_write(screen, inner.x + 4, y, label,
                     style_bold(style_bg(style_fg(selected ? PAL_TEXT : PAL_MUTED),
                                         PAL_PANEL)));
        free(label);
        if (inner.w >= 20) {
            write_right(screen, inner.x + 4, y, inner.w - 5,
                        MESA_EXAMPLES[i].title,
                        style_bg(style_fg(PAL_FAINT), PAL_PANEL));
        }
        y++;
    }
    if (y + 1 < inner.y + inner.h) {
        y += 1;
        char *hint = truncate_text("مثال N سے کھولیں", inner.w);
        screen_write(screen, inner.x, y, hint,
                     style_dim(style_bg(style_fg(PAL_FAINT), PAL_PANEL)));
        free(hint);
    }
}

static void render_editor(App *app, Screen *screen, Rect rect) {
    const Node *node = find_node(K_EDITOR);
    MesaString title;
    mesa_string_init(&title);
    mesa_string_append(&title, node_text(node, "فارمولا ایڈیٹر"));
    if (app->editing) mesa_string_append(&title, " · ترمیم");
    draw_panel(screen, rect, title.data, node_detail(node));
    mesa_string_free(&title);
    Rect inner = rect_inner(rect);
    if (inner.w <= 1 || inner.h <= 0) return;
    if (app->source[0] == '\0') {
        char *empty = truncate_text("ماخذ خالی ہے · ترمیم لکھیں", inner.w);
        screen_write(screen, inner.x, inner.y, empty,
                     style_dim(style_bg(style_fg(PAL_FAINT), PAL_PANEL)));
        free(empty);
        return;
    }
    size_t line_count = 0;
    char **lines = split_lines(app->source, &line_count);
    size_t error_line =
        app->report.error.message ? app->report.error.line : 0;
    const int number_width = 3;
    for (size_t i = 0; i < line_count && (int)i < inner.h; i++) {
        int y = inner.y + (int)i;
        char number[16];
        snprintf(number, sizeof(number), "%3zu", i + 1);
        screen_write(screen, inner.x, y, number,
                     style_dim(style_bg(style_fg(PAL_FAINT), PAL_PANEL)));
        screen_write(screen, inner.x + number_width + 1, y, "│",
                     style_bg(style_fg(PAL_LINE), PAL_PANEL));
        int code_width = inner.w - number_width - 2;
        char *text = truncate_text(lines[i], code_width);
        Style style;
        if (error_line == i + 1) {
            style = style_bold(style_bg(style_fg(PAL_RED), PAL_PANEL));
        } else if (lines[i][0] == '#' ||
                   (lines[i][0] == ' ' &&
                    strlen(lines[i]) > 1 && lines[i][1] == '#')) {
            style = style_bg(style_fg(PAL_FAINT), PAL_PANEL);
        } else {
            style = style_bg(style_fg(PAL_TEXT), PAL_PANEL);
        }
        screen_write(screen, inner.x + number_width + 2, y, text, style);
        free(text);
    }
    free_lines(lines, line_count);
}

static void render_grid(App *app, Screen *screen, Rect rect) {
    const Node *node = find_node(K_GRID);
    draw_panel(screen, rect, node_text(node, "میسا شیٹ"), node_detail(node));
    Rect inner = rect_inner(rect);
    if (inner.w < 12 || inner.h < 3) return;
    const int row_label = 3;
    const int columns = 8;
    int cell_width = (inner.w - row_label) / columns;
    if (cell_width < 3) cell_width = 3;
    Style header_style =
        style_bold(style_bg(style_fg(PAL_BLUE), PAL_PANEL));
    Style line_style = style_bg(style_fg(PAL_SOFT), PAL_PANEL);
    Style label_style = style_bg(style_fg(PAL_FAINT), PAL_PANEL);
    for (int column = 0; column < columns; column++) {
        char label[2] = {(char)('A' + column), '\0'};
        int x = inner.x + row_label + column * cell_width;
        write_centered(screen, x, inner.y, cell_width, label, header_style);
    }
    int separator_y = inner.y + 1;
    for (int x = inner.x + row_label;
         x < inner.x + row_label + cell_width * columns; x++) {
        screen_put(screen, x, separator_y, 0x2500, line_style);
    }
    int data_rows = inner.h - 2;
    if (data_rows < 0) data_rows = 0;
    for (int column = 0; column < columns; column++) {
        Rgb band = column % 2 == 0 ? PAL_PANEL : PAL_PANEL2;
        int x = inner.x + row_label + column * cell_width;
        Rect cell_band = {x, inner.y + 2, cell_width, data_rows};
        screen_fill(screen, cell_band,
                    style_bg(style_fg(PAL_TEXT), band));
    }
    for (int row_index = 0; row_index < data_rows; row_index++) {
        unsigned row = (unsigned)row_index + 1;
        int y = inner.y + 2 + row_index;
        char label[16];
        snprintf(label, sizeof(label), "%2u", row);
        screen_write(screen, inner.x, y, label, label_style);
        screen_write(screen, inner.x + row_label - 1, y, "│", line_style);
        for (int column = 0; column < columns; column++) {
            char name[8];
            snprintf(name, sizeof(name), "%c%u", 'A' + column, row);
            int x = inner.x + row_label + column * cell_width;
            Rgb band = column % 2 == 0 ? PAL_PANEL : PAL_PANEL2;
            const MesaCellView *cell = find_cell(app, name);
            if (!cell || cell->display[0] == '\0') continue;
            char *display = truncate_text(cell->display, cell_width);
            Style style;
            if (cell->formula) {
                style = style_bg(style_fg(PAL_BLUE), band);
            } else if (mesa_is_literal_number(cell->display)) {
                style = style_bg(style_fg(PAL_GREEN), band);
            } else {
                style = style_bg(style_fg(PAL_TEXT), band);
            }
            if (is_rtl(display)) {
                write_right(screen, x, y, cell_width, display, style);
            } else {
                screen_write(screen, x, y, display, style);
            }
            free(display);
        }
    }
}

static void render_results(App *app, Screen *screen, Rect rect) {
    const Node *node = find_node(K_RESULTS);
    draw_panel(screen, rect, node_text(node, "نتائج"), node_detail(node));
    Rect inner = rect_inner(rect);
    if (inner.w <= 1 || inner.h <= 0) return;
    int y = inner.y;
    if (app->report.error.message) {
        char *rendered = mesa_error_render(&app->report.error);
        char *fitted = truncate_text(rendered, inner.w);
        screen_write(screen, inner.x, y, fitted,
                     style_bold(style_bg(style_fg(PAL_RED), PAL_PANEL)));
        free(fitted);
        free(rendered);
        y++;
    }
    if (app->report.show_count == 0) {
        if (y < inner.y + inner.h) {
            char *empty = truncate_text("کوئی دکھائیں نتیجہ نہیں", inner.w);
            screen_write(screen, inner.x, y, empty,
                         style_dim(style_bg(style_fg(PAL_FAINT), PAL_PANEL)));
            free(empty);
        }
        return;
    }
    for (size_t i = 0; i < app->report.show_count; i++) {
        if (y >= inner.y + inner.h) break;
        const MesaShowView *show = &app->report.shows[i];
        screen_write(screen, inner.x, y, show->name,
                     style_bold(style_bg(style_fg(PAL_BLUE), PAL_PANEL)));
        screen_write(screen, inner.x + text_width(show->name), y, " = ",
                     style_bg(style_fg(PAL_FAINT), PAL_PANEL));
        int value_x = inner.x + text_width(show->name) + 3;
        int room = inner.x + inner.w - value_x;
        if (room < 0) room = 0;
        write_label(screen, value_x, y, room, show->display,
                    style_bg(style_fg(PAL_GREEN), PAL_PANEL));
        y++;
    }
}

static void render_output(App *app, Screen *screen, Rect rect) {
    const Node *node = find_node(K_OUTPUT);
    draw_panel(screen, rect, node_text(node, "اخراج"), node_detail(node));
    Rect inner = rect_inner(rect);
    if (inner.w <= 1 || inner.h <= 0) return;
    size_t line_count = 0;
    char **lines = split_lines(app->report.output, &line_count);
    char *error_rendered = NULL;
    if (app->report.error.message) {
        error_rendered = mesa_error_render(&app->report.error);
    }
    size_t total = line_count + (error_rendered ? 1 : 0);
    if (total == 0) {
        char *empty = truncate_text("ابھی کوئی اخراج نہیں · چلائیں", inner.w);
        screen_write(screen, inner.x, inner.y, empty,
                     style_dim(style_bg(style_fg(PAL_FAINT), PAL_PANEL)));
        free(empty);
        free_lines(lines, line_count);
        return;
    }
    size_t start = total > (size_t)inner.h ? total - (size_t)inner.h : 0;
    for (size_t index = start; index < total; index++) {
        const char *line = index < line_count ? lines[index] : error_rendered;
        int y = inner.y + (int)(index - start);
        bool is_error = strncmp(line, "Mesa error", 10) == 0;
        screen_write(screen, inner.x, y, "› ",
                     style_dim(style_bg(style_fg(PAL_FAINT), PAL_PANEL)));
        char *fitted = truncate_text(line, inner.w - 2);
        screen_write(screen, inner.x + 2, y, fitted,
                     is_error
                         ? style_bg(style_fg(PAL_RED), PAL_PANEL)
                         : style_bg(style_fg(PAL_MUTED), PAL_PANEL));
        free(fitted);
    }
    free(error_rendered);
    free_lines(lines, line_count);
}

static void render_help(App *app, Screen *screen, Rect rect) {
    const Node *node = find_node(K_HELP);
    draw_panel(screen, rect, node_text(node, "مدد"), node_detail(node));
    Rect inner = rect_inner(rect);
    if (inner.w <= 1 || inner.h <= 0) return;
    Style style = style_bg(style_fg(PAL_MUTED), PAL_PANEL);
    Style command_style =
        style_bold(style_bg(style_fg(PAL_ORANGE), PAL_PANEL));
    const char *commands[] = {"چلائیں", "مثال N", "ترمیم", "صاف", "مدد", "اختتام"};
    int x = inner.x;
    int y = inner.y;
    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
        MesaString label;
        mesa_string_init(&label);
        mesa_string_appendf(&label, " %s ", commands[i]);
        if (x + text_width(label.data) > inner.x + inner.w) {
            x = inner.x;
            y++;
            if (y >= inner.y + inner.h) {
                mesa_string_free(&label);
                break;
            }
        }
        screen_write(screen, x, y, label.data, command_style);
        x += text_width(label.data) + 1;
        mesa_string_free(&label);
    }
    if (y + 1 < inner.y + inner.h) {
        y += 1;
        char *hint = truncate_text("ترمیم: ہر سطر · ختم :اختتام", inner.w);
        screen_write(screen, inner.x, y, hint, style_dim(style));
        free(hint);
    }
    if (app->help_open && y + 1 < inner.y + inner.h) {
        y += 1;
        char *hint = truncate_text("مثال 1..4 ورک شیٹ کھولتا ہے", inner.w);
        screen_write(screen, inner.x, y, hint, style_dim(style));
        free(hint);
    }
}

static void render_status(App *app, Screen *screen, Rect rect) {
    draw_panel(screen, rect, "حالت", "");
    Rect inner = rect_inner(rect);
    if (inner.w <= 1 || inner.h <= 0) return;
    Rgb color = app->status_kind == STATUS_OK
                    ? PAL_GREEN
                    : (app->status_kind == STATUS_ERROR ? PAL_RED : PAL_BLUE);
    char *message = truncate_text(app->status_message, inner.w);
    screen_write(screen, inner.x, inner.y, message,
                 style_bold(style_bg(style_fg(color), PAL_PANEL)));
    free(message);
    MesaString right;
    mesa_string_init(&right);
    mesa_string_appendf(&right,
                        "منظر: %s · مثال: %s · %zu خلیے · %d×%d",
                        app->view, MESA_EXAMPLES[app->example].file,
                        app->report.cell_count, app->width, app->height);
    write_right(screen, inner.x, inner.y, inner.w, right.data,
                style_bg(style_fg(PAL_FAINT), PAL_PANEL));
    mesa_string_free(&right);
}

static void render_button(Screen *screen, Rect rect, const Node *node) {
    if (!node->label || !node->label[0]) return;
    Style style = node->primary
                      ? style_bold(style_bg(style_fg(PAL_BG), PAL_BLUE))
                      : style_reverse(style_bg(style_fg(PAL_TEXT), PAL_PANEL));
    screen_fill(screen, rect, style);
    MesaString text;
    mesa_string_init(&text);
    mesa_string_appendf(&text, "[ %s ]", node->label);
    write_centered(screen, rect.x, rect.y, rect.w, text.data, style);
    mesa_string_free(&text);
}

static void render_label(Screen *screen, Rect rect, const Node *node) {
    const char *text = node->label;
    if (!text || !text[0] || rect.w <= 0) return;
    Rgb color = PAL_TEXT;
    if (node->tone) {
        if (strcmp(node->tone, "دھیما") == 0) color = PAL_MUTED;
        else if (strcmp(node->tone, "مدھم") == 0) color = PAL_FAINT;
        else if (strcmp(node->tone, "نیلا") == 0) color = PAL_BLUE;
        else if (strcmp(node->tone, "نارنجی") == 0) color = PAL_ORANGE;
        else if (strcmp(node->tone, "سبز") == 0) color = PAL_GREEN;
        else if (strcmp(node->tone, "سرخ") == 0) color = PAL_RED;
    }
    write_label(screen, rect.x, rect.y, rect.w, text,
                style_bg(style_fg(color), PAL_BG));
}

static Screen app_render(App *app) {
    Screen screen;
    screen_init(&screen, app->width, app->height,
                style_bg(style_fg(PAL_TEXT), PAL_BG));
    for (size_t i = 0; i < UI_NODE_COUNT; i++) {
        const Node *node = &UI_NODES[i];
        if (node->when && strcmp(node->when, app->view) != 0) continue;
        Rect rect;
        if (!node_rect(node, app->width, app->height, &rect)) continue;
        switch (node->kind) {
            case K_WINDOW: render_window(app, &screen, rect); break;
            case K_TABS: render_tabs(app, &screen, rect); break;
            case K_EXAMPLES: render_examples(app, &screen, rect); break;
            case K_EDITOR: render_editor(app, &screen, rect); break;
            case K_GRID: render_grid(app, &screen, rect); break;
            case K_RESULTS: render_results(app, &screen, rect); break;
            case K_OUTPUT: render_output(app, &screen, rect); break;
            case K_HELP: render_help(app, &screen, rect); break;
            case K_STATUS: render_status(app, &screen, rect); break;
            case K_BUTTON: render_button(&screen, rect, node); break;
            case K_LABEL: render_label(&screen, rect, node); break;
        }
    }
    return screen;
}

/* =========================================================================
 * Terminal size and public entry points
 * ====================================================================== */

static bool terminal_size(int *cols, int *rows) {
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 &&
        ws.ws_row > 0) {
        *cols = ws.ws_col;
        *rows = ws.ws_row;
        return true;
    }
    const char *c = getenv("COLUMNS");
    const char *r = getenv("LINES");
    if (c && r) {
        char *end = NULL;
        long cv = strtol(c, &end, 10);
        if (end != c && *end == '\0' && cv > 0) {
            long rv = strtol(r, &end, 10);
            if (end != r && *end == '\0' && rv > 0) {
                *cols = (int)cv;
                *rows = (int)rv;
                return true;
            }
        }
    }
    return false;
}

static int clamp_width(int width) {
    if (width < 40) return 40;
    if (width > 240) return 240;
    return width;
}

static int clamp_height(int height) {
    if (height < 12) return 12;
    if (height > 80) return 80;
    return height;
}

int mesa_tui_dump(int width, int height) {
    mesa_runtime_init();
    int cols = clamp_width(width >= 0 ? width : 100);
    int rows = clamp_height(height >= 0 ? height : 32);
    App app;
    app_new(&app, cols, rows);
    Screen screen = app_render(&app);
    char *plain = screen_to_plain(&screen);
    printf("%s\n", plain);
    free(plain);
    screen_free(&screen);
    app_free(&app);
    return 0;
}

static char *read_line_cmd(FILE *input, const char *prompt) {
    fputs(prompt, stdout);
    fflush(stdout);
    char *line = NULL;
    size_t cap = 0;
    ssize_t n = getline(&line, &cap, input);
    if (n < 0) {
        free(line);
        return NULL;
    }
    return line;
}

static char *trim_owned(char *line) {
    size_t len = strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
        line[--len] = '\0';
    }
    size_t start = 0;
    while (line[start] == ' ' || line[start] == '\t' || line[start] == '\r' ||
           line[start] == '\n') {
        start++;
    }
    while (len > start && (line[len - 1] == ' ' || line[len - 1] == '\t')) {
        line[--len] = '\0';
    }
    if (start > 0) memmove(line, line + start, len - start + 1);
    return line;
}

static bool starts_with(const char *text, const char *prefix) {
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

static void render_to_stdout(App *app, bool color) {
    Screen screen = app_render(app);
    if (color) {
        char *ansi = screen_to_ansi(&screen);
        printf("\x1b[2J\x1b[H%s\n", ansi);
        free(ansi);
    } else {
        char *plain = screen_to_plain(&screen);
        printf("%s\n", plain);
        free(plain);
    }
    screen_free(&screen);
    fflush(stdout);
}

int mesa_tui_interactive(int width, int height, bool force_ansi) {
    mesa_runtime_init();
    int term_cols = 100, term_rows = 32;
    terminal_size(&term_cols, &term_rows);
    int cols = clamp_width(width >= 0 ? width : term_cols);
    int rows = clamp_height(height >= 0 ? height : term_rows);
    int frame_rows;
    if (height >= 0) {
        frame_rows = rows;
    } else {
        frame_rows = rows - 1;
        if (frame_rows < 11) frame_rows = 11;
    }
    App app;
    app_new(&app, cols, frame_rows);
    bool color = isatty(STDOUT_FILENO) != 0 || force_ansi;
    for (;;) {
        render_to_stdout(&app, color);
        char *raw = read_line_cmd(stdin, "⟩ ");
        if (!raw) break;
        char *command = trim_owned(raw);
        if (command[0] == '\0') {
            app_set_status(&app, STATUS_INFO, "خالی کمانڈ · مدد دیکھیں");
            free(raw);
            continue;
        }
        if (strcmp(command, "چلائیں") == 0) {
            app_run_source(&app);
        } else if (strcmp(command, "اختتام") == 0) {
            free(raw);
            break;
        } else if (strcmp(command, "صاف") == 0) {
            app_clear(&app);
        } else if (strcmp(command, "مدد") == 0) {
            app.help_open = !app.help_open;
            app_set_status(&app, STATUS_INFO,
                           app.help_open ? "مدد کھلی ہے" : "مختصر مدد");
        } else if (strcmp(command, "ترمیم") == 0) {
            app.editing = true;
            app_set_status(&app, STATUS_INFO,
                           "ترمیم: ہر سطر لکھیں، ختم :اختتام");
            render_to_stdout(&app, color);
            printf("ترمیم شروع — ختم کرنے کے لیے :اختتام\n");
            fflush(stdout);
            MesaString source;
            mesa_string_init(&source);
            bool finished = false;
            for (;;) {
                char *line = read_line_cmd(stdin, "… ");
                if (!line) break;
                size_t line_len = strlen(line);
                char *trimmed = slice_dup(line, line_len);
                trim_owned(trimmed);
                if (strcmp(trimmed, ":اختتام") == 0) {
                    free(trimmed);
                    free(line);
                    finished = true;
                    break;
                }
                free(trimmed);
                mesa_string_append_n(&source, line, line_len);
                if (line_len == 0 || line[line_len - 1] != '\n') {
                    mesa_string_append_char(&source, '\n');
                }
                free(line);
            }
            app.editing = false;
            if (finished) {
                free(app.source);
                app.source = mesa_string_take(&source);
                app_run_source(&app);
                app_set_status(&app, STATUS_OK,
                               "ترمیم محفوظ · دوبارہ چلایا گیا");
            } else {
                mesa_string_free(&source);
                app_set_status(&app, STATUS_INFO,
                               "ترمیم بغیر تبدیلی بند ہو گئی");
                free(raw);
                break;
            }
        } else if (starts_with(command, "مثال")) {
            const char *rest = command + strlen("مثال");
            while (*rest == ' ' || *rest == '\t') rest++;
            char *end = NULL;
            long number = strtol(rest, &end, 10);
            bool valid = end != rest;
            while (valid && *end) {
                if (*end != ' ' && *end != '\t') valid = false;
                end++;
            }
            int n = valid && number > 0 && number <= 4 ? (int)number : 0;
            if (!app_load_example(&app, n)) {
                app_set_status(&app, STATUS_ERROR,
                               "مثال 1 سے 4 تک ہی دستیاب ہے");
            }
        } else {
            char *short_cmd = truncate_text(command, 30);
            app_set_status(&app, STATUS_ERROR, "نامعلوم کمانڈ: %s · مدد دیکھیں",
                           short_cmd);
            free(short_cmd);
        }
        free(raw);
    }
    app_free(&app);
    printf("\n");
    printf("میسا شیٹ · ٹرمینل انٹرفیس بند۔\n");
    return 0;
}
