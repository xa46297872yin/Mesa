#define _POSIX_C_SOURCE 200809L

#include "mesa.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <locale.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <wchar.h>
#include <wctype.h>

/* =========================================================================
 * Small utilities
 * ====================================================================== */

static void *xmalloc(size_t size) {
    void *p = malloc(size ? size : 1);
    if (!p) {
        fputs("Mesa: out of memory\n", stderr);
        abort();
    }
    return p;
}

static void *xrealloc(void *ptr, size_t size) {
    void *p = realloc(ptr, size ? size : 1);
    if (!p) {
        fputs("Mesa: out of memory\n", stderr);
        abort();
    }
    return p;
}

static char *xstrdup(const char *text) {
    if (!text) {
        text = "";
    }
    size_t len = strlen(text);
    char *copy = xmalloc(len + 1);
    memcpy(copy, text, len + 1);
    return copy;
}

static char *xstrndup(const char *text, size_t len) {
    char *copy = xmalloc(len + 1);
    memcpy(copy, text, len);
    copy[len] = '\0';
    return copy;
}

void mesa_string_init(MesaString *s) {
    s->data = NULL;
    s->len = 0;
    s->cap = 0;
}

void mesa_string_free(MesaString *s) {
    free(s->data);
    s->data = NULL;
    s->len = 0;
    s->cap = 0;
}

void mesa_string_reserve(MesaString *s, size_t extra) {
    if (extra > SIZE_MAX - s->len - 1) {
        fputs("Mesa: string too large\n", stderr);
        abort();
    }
    size_t need = s->len + extra + 1;
    if (need <= s->cap) {
        return;
    }
    size_t cap = s->cap ? s->cap : 64;
    while (cap < need) {
        cap *= 2;
    }
    s->data = xrealloc(s->data, cap);
    s->cap = cap;
    if (s->len == 0) {
        s->data[0] = '\0';
    }
}

void mesa_string_append_n(MesaString *s, const char *bytes, size_t len) {
    mesa_string_reserve(s, len);
    if (len) {
        memcpy(s->data + s->len, bytes, len);
        s->len += len;
    }
    s->data[s->len] = '\0';
}

void mesa_string_append(MesaString *s, const char *text) {
    if (text) {
        mesa_string_append_n(s, text, strlen(text));
    }
}

void mesa_string_append_char(MesaString *s, char c) {
    mesa_string_reserve(s, 1);
    s->data[s->len++] = c;
    s->data[s->len] = '\0';
}

void mesa_string_append_codepoint(MesaString *s, unsigned int cp) {
    char out[4];
    size_t n;
    if (cp <= 0x7f) {
        out[0] = (char)cp;
        n = 1;
    } else if (cp <= 0x7ff) {
        out[0] = (char)(0xc0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3f));
        n = 2;
    } else if (cp <= 0xffff) {
        out[0] = (char)(0xe0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3f));
        out[2] = (char)(0x80 | (cp & 0x3f));
        n = 3;
    } else if (cp <= 0x10ffff) {
        out[0] = (char)(0xf0 | (cp >> 18));
        out[1] = (char)(0x80 | ((cp >> 12) & 0x3f));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3f));
        out[3] = (char)(0x80 | (cp & 0x3f));
        n = 4;
    } else {
        out[0] = '?';
        n = 1;
    }
    mesa_string_append_n(s, out, n);
}

void mesa_string_appendf(MesaString *s, const char *fmt, ...) {
    va_list ap;
    va_list copy;
    va_start(ap, fmt);
    va_copy(copy, ap);
    int need = vsnprintf(NULL, 0, fmt, copy);
    va_end(copy);
    if (need > 0) {
        mesa_string_reserve(s, (size_t)need);
        vsnprintf(s->data + s->len, (size_t)need + 1, fmt, ap);
        s->len += (size_t)need;
    }
    va_end(ap);
}

char *mesa_string_take(MesaString *s) {
    if (!s->data) {
        return xstrdup("");
    }
    char *out = s->data;
    s->data = NULL;
    s->len = 0;
    s->cap = 0;
    return out;
}

static bool error_set(MesaError *err, size_t line, const char *fmt, ...) {
    if (err->message) {
        free(err->message);
        err->message = NULL;
    }
    va_list ap;
    va_list copy;
    va_start(ap, fmt);
    va_copy(copy, ap);
    int need = vsnprintf(NULL, 0, fmt, copy);
    va_end(copy);
    if (need < 0) {
        err->message = xstrdup("خطا");
    } else {
        err->message = xmalloc((size_t)need + 1);
        vsnprintf(err->message, (size_t)need + 1, fmt, ap);
    }
    va_end(ap);
    err->line = line;
    return false;
}

void mesa_error_free(MesaError *error) {
    free(error->message);
    error->message = NULL;
    error->line = 0;
}

char *mesa_error_render(const MesaError *error) {
    if (!error->message) {
        return xstrdup("");
    }
    MesaString out;
    mesa_string_init(&out);
    mesa_string_appendf(&out, "Mesa error [line %zu]: %s", error->line,
                        error->message);
    return mesa_string_take(&out);
}

/* =========================================================================
 * Arena: tokens, strings and the complete AST live until one execution ends.
 * ====================================================================== */

typedef struct ArenaBlock {
    struct ArenaBlock *next;
    size_t cap;
    size_t used;
    unsigned char data[];
} ArenaBlock;

typedef struct Arena {
    ArenaBlock *head;
} Arena;

static void arena_init(Arena *arena) {
    arena->head = NULL;
}

static void *arena_alloc(Arena *arena, size_t size) {
    size = (size + 7u) & ~(size_t)7u;
    if (size == 0) {
        size = 8;
    }
    ArenaBlock *block = arena->head;
    if (!block || block->cap - block->used < size) {
        size_t cap = size > 4096 ? size : 16384;
        block = xmalloc(sizeof(*block) + cap);
        block->next = arena->head;
        block->cap = cap;
        block->used = 0;
        arena->head = block;
    }
    void *ptr = block->data + block->used;
    block->used += size;
    memset(ptr, 0, size);
    return ptr;
}

static char *arena_strndup(Arena *arena, const char *text, size_t len) {
    char *out = arena_alloc(arena, len + 1);
    memcpy(out, text, len);
    out[len] = '\0';
    return out;
}

static char *arena_strdup(Arena *arena, const char *text) {
    return arena_strndup(arena, text, strlen(text));
}

static void arena_free(Arena *arena) {
    ArenaBlock *block = arena->head;
    while (block) {
        ArenaBlock *next = block->next;
        free(block);
        block = next;
    }
    arena->head = NULL;
}

/* =========================================================================
 * UTF-8 and Unicode classification
 * ====================================================================== */

/* Decode one code point.  On malformed input returns U+FFFD and advances one
 * byte, matching the lossless "replacement character" style of a hand-written
 * lexer.  Valid inputs in this project are always UTF-8. */
static size_t utf8_decode(const char *s, size_t len, size_t pos,
                          uint32_t *out_cp) {
    const unsigned char *p = (const unsigned char *)s + pos;
    size_t remain = len - pos;
    unsigned char b0 = p[0];
    if (b0 < 0x80) {
        *out_cp = b0;
        return 1;
    }
    size_t need;
    uint32_t cp;
    if ((b0 & 0xe0) == 0xc0) {
        need = 2;
        cp = b0 & 0x1f;
    } else if ((b0 & 0xf0) == 0xe0) {
        need = 3;
        cp = b0 & 0x0f;
    } else if ((b0 & 0xf8) == 0xf0) {
        need = 4;
        cp = b0 & 0x07;
    } else {
        *out_cp = 0xfffd;
        return 1;
    }
    if (remain < need) {
        *out_cp = 0xfffd;
        return 1;
    }
    for (size_t i = 1; i < need; i++) {
        if ((p[i] & 0xc0) != 0x80) {
            *out_cp = 0xfffd;
            return 1;
        }
        cp = (cp << 6) | (p[i] & 0x3f);
    }
    if ((need == 2 && cp < 0x80) || (need == 3 && cp < 0x800) ||
        (need == 4 && cp < 0x10000) || cp > 0x10ffff ||
        (cp >= 0xd800 && cp <= 0xdfff)) {
        *out_cp = 0xfffd;
        return 1;
    }
    *out_cp = cp;
    return need;
}

bool mesa_utf8_valid(const char *bytes, size_t len) {
    size_t pos = 0;
    while (pos < len) {
        const unsigned char *p = (const unsigned char *)bytes + pos;
        size_t remain = len - pos;
        if (p[0] < 0x80) {
            pos++;
            continue;
        }
        size_t need;
        uint32_t cp;
        if ((p[0] & 0xe0) == 0xc0) {
            need = 2;
            cp = p[0] & 0x1f;
        } else if ((p[0] & 0xf0) == 0xe0) {
            need = 3;
            cp = p[0] & 0x0f;
        } else if ((p[0] & 0xf8) == 0xf0) {
            need = 4;
            cp = p[0] & 0x07;
        } else {
            return false;
        }
        if (remain < need) return false;
        for (size_t i = 1; i < need; i++) {
            if ((p[i] & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (p[i] & 0x3f);
        }
        if ((need == 2 && cp < 0x80) || (need == 3 && cp < 0x800) ||
            (need == 4 && cp < 0x10000) || cp > 0x10ffff ||
            (cp >= 0xd800 && cp <= 0xdfff)) {
            return false;
        }
        pos += need;
    }
    return true;
}

size_t mesa_utf8_codepoint_count(const char *bytes, size_t len) {
    size_t pos = 0;
    size_t count = 0;
    while (pos < len) {
        uint32_t cp;
        pos += utf8_decode(bytes, len, pos, &cp);
        count++;
    }
    return count;
}

void mesa_runtime_init(void) {
    static bool initialized = false;
    if (initialized) {
        return;
    }
    initialized = true;
#if defined(__APPLE__) || defined(__linux__)
    if (!setlocale(LC_CTYPE, "")) {
        setlocale(LC_CTYPE, "en_US.UTF-8");
    }
    /* Some minimal containers expose only the C locale.  ASCII identifiers
     * still work there, but try the usual UTF-8 aliases before giving up. */
    if (MB_CUR_MAX < 2) {
        if (!setlocale(LC_CTYPE, "en_US.UTF-8")) {
            (void)setlocale(LC_CTYPE, "C.UTF-8");
        }
    }
#endif
}

static bool is_unicode_letter(uint32_t cp) {
    if (cp > 0x10ffff) {
        return false;
    }
#if WCHAR_MAX >= 0x10FFFF
    return iswalpha((wint_t)cp) != 0;
#else
    if (cp <= 0xffff) {
        return iswalpha((wint_t)cp) != 0;
    }
    return cp >= 0x10000 && cp <= 0x1ffff;
#endif
}

static bool is_unicode_alnum(uint32_t cp) {
    if (cp > 0x10ffff) {
        return false;
    }
#if WCHAR_MAX >= 0x10FFFF
    return iswalnum((wint_t)cp) != 0;
#else
    if (cp <= 0xffff) {
        return iswalnum((wint_t)cp) != 0;
    }
    return cp >= 0x10000 && cp <= 0x1ffff;
#endif
}

static bool is_combining_mark(uint32_t cp) {
    return (cp >= 0x0300 && cp <= 0x036f) ||
           (cp >= 0x0610 && cp <= 0x061a) ||
           (cp >= 0x064b && cp <= 0x065f) || cp == 0x0670 ||
           (cp >= 0x06d6 && cp <= 0x06dc) ||
           (cp >= 0x06df && cp <= 0x06e4) ||
           (cp >= 0x06e7 && cp <= 0x06e8) ||
           (cp >= 0x06ea && cp <= 0x06ed) || cp == 0x200c || cp == 0x200d;
}

static bool is_word_start(uint32_t cp) {
    return is_unicode_letter(cp) || cp == '_';
}

static bool is_word_continue(uint32_t cp) {
    return is_unicode_alnum(cp) || cp == '_' || is_combining_mark(cp);
}

/* =========================================================================
 * Lexer + AST types
 * ====================================================================== */

typedef enum TokKind {
    TK_NUM, TK_TEXT, TK_BOOL, TK_CELL, TK_IDENT,
    TK_PLUS, TK_MINUS, TK_STAR, TK_SLASH, TK_PERCENT,
    TK_EQEQ, TK_BANGEQ, TK_LT, TK_LE, TK_GT, TK_GE,
    TK_EQ, TK_COLON, TK_LPAREN, TK_RPAREN, TK_COMMA,
    TK_SHOW, TK_GRID, TK_IF, TK_THEN, TK_ELSE, TK_LET, TK_SET,
    TK_WHILE, TK_FUNCTION, TK_RETURN, TK_END,
    TK_NEWLINE, TK_SEMI, TK_EMPTY, TK_EOF
} TokKind;

typedef struct Token {
    TokKind kind;
    size_t line;
    double number;
    char *text;
    unsigned col;
    unsigned row;
    bool boolean;
} Token;

typedef struct TokenVec {
    Token *items;
    size_t count;
    size_t cap;
} TokenVec;

static void tokenvec_push(TokenVec *vec, Token token) {
    if (vec->count == vec->cap) {
        vec->cap = vec->cap ? vec->cap * 2 : 64;
        vec->items = xrealloc(vec->items, vec->cap * sizeof(*vec->items));
    }
    vec->items[vec->count++] = token;
}

static void tokenvec_free(TokenVec *vec) {
    free(vec->items);
    vec->items = NULL;
    vec->count = 0;
    vec->cap = 0;
}

static bool tokenize(Arena *arena, const char *src, size_t len, TokenVec *out,
                     MesaError *err) {
    memset(out, 0, sizeof(*out));
    size_t i = 0;
    size_t line = 1;

#define PUSH_SIMPLE(k_) \
    do { \
        Token _t = {0}; \
        _t.kind = (k_); \
        _t.line = line; \
        tokenvec_push(out, _t); \
    } while (0)

    while (i < len) {
        uint32_t cp;
        size_t n = utf8_decode(src, len, i, &cp);
        if (cp == '\n') {
            PUSH_SIMPLE(TK_NEWLINE);
            line++;
            i += n;
            continue;
        }
        if (cp == ' ' || cp == '\t' || cp == '\r') {
            i += n;
            continue;
        }
        if (cp == '#') {
            while (i < len && src[i] != '\n') {
                i++;
            }
            continue;
        }
        if (cp == '/' && i + 1 < len && src[i + 1] == '/') {
            while (i < len && src[i] != '\n') {
                i++;
            }
            continue;
        }
        if (cp >= '0' && cp <= '9') {
            size_t start = i;
            while (i < len && src[i] >= '0' && src[i] <= '9') {
                i++;
            }
            if (i < len && src[i] == '.') {
                i++;
                while (i < len && src[i] >= '0' && src[i] <= '9') {
                    i++;
                }
            }
            char *word = xstrndup(src + start, i - start);
            char *endptr = NULL;
            errno = 0;
            double value = strtod(word, &endptr);
            bool ok = endptr && endptr != word && *endptr == '\0';
            if (!ok) {
                bool failed = error_set(err, line, "غلط عدد `%s`", word);
                free(word);
                tokenvec_free(out);
                return failed;
            }
            free(word);
            Token t = {0};
            t.kind = TK_NUM;
            t.line = line;
            t.number = value;
            tokenvec_push(out, t);
            continue;
        }
        if (cp == '.' && i + 1 < len && src[i + 1] >= '0' &&
            src[i + 1] <= '9') {
            size_t start = i;
            i++;
            while (i < len && src[i] >= '0' && src[i] <= '9') {
                i++;
            }
            char *word = xstrndup(src + start, i - start);
            char *endptr = NULL;
            double value = strtod(word, &endptr);
            bool ok = endptr && *endptr == '\0';
            if (!ok) {
                error_set(err, line, "غلط عدد `%s`", word);
                free(word);
                tokenvec_free(out);
                return false;
            }
            free(word);
            Token t = {0};
            t.kind = TK_NUM;
            t.line = line;
            t.number = value;
            tokenvec_push(out, t);
            continue;
        }
        if (cp == '"') {
            size_t start_line = line;
            i++;
            MesaString text;
            mesa_string_init(&text);
            bool closed = false;
            while (i < len) {
                uint32_t ch;
                size_t clen = utf8_decode(src, len, i, &ch);
                if (ch == '"') {
                    i += clen;
                    closed = true;
                    break;
                }
                if (ch == '\\') {
                    i += clen;
                    if (i >= len) {
                        mesa_string_free(&text);
                        error_set(err, line, "غیر مختتم ایسکیپ ترتیب");
                        tokenvec_free(out);
                        return false;
                    }
                    uint32_t esc;
                    size_t elen = utf8_decode(src, len, i, &esc);
                    if (esc == '"') {
                        mesa_string_append_char(&text, '"');
                    } else if (esc == '\\') {
                        mesa_string_append_char(&text, '\\');
                    } else if (esc == 'n') {
                        mesa_string_append_char(&text, '\n');
                    } else if (esc == 't') {
                        mesa_string_append_char(&text, '\t');
                    } else {
                        MesaString token;
                        mesa_string_init(&token);
                        mesa_string_append_char(&token, '\\');
                        mesa_string_append_codepoint(&token, esc);
                        error_set(err, line, "نامعلوم ایسکیپ `%s`", token.data);
                        mesa_string_free(&token);
                        mesa_string_free(&text);
                        tokenvec_free(out);
                        return false;
                    }
                    i += elen;
                    continue;
                }
                if (ch == '\n') {
                    mesa_string_free(&text);
                    error_set(err, line, "غیر مختتم متنی لٹرل");
                    tokenvec_free(out);
                    return false;
                }
                mesa_string_append_n(&text, src + i, clen);
                i += clen;
            }
            if (!closed) {
                mesa_string_free(&text);
                error_set(err, start_line, "غیر مختتم متنی لٹرل");
                tokenvec_free(out);
                return false;
            }
            Token t = {0};
            t.kind = TK_TEXT;
            t.line = line;
            t.text = arena_strndup(arena, text.data ? text.data : "", text.len);
            tokenvec_push(out, t);
            mesa_string_free(&text);
            continue;
        }
        /* multi-character and single-character operators */
        if (cp == '+') { PUSH_SIMPLE(TK_PLUS); i += n; continue; }
        if (cp == '-') { PUSH_SIMPLE(TK_MINUS); i += n; continue; }
        if (cp == '*') { PUSH_SIMPLE(TK_STAR); i += n; continue; }
        if (cp == '/') { PUSH_SIMPLE(TK_SLASH); i += n; continue; }
        if (cp == '%') { PUSH_SIMPLE(TK_PERCENT); i += n; continue; }
        if (cp == '=') {
            if (i + 1 < len && src[i + 1] == '=') {
                PUSH_SIMPLE(TK_EQEQ);
                i += 2;
            } else {
                PUSH_SIMPLE(TK_EQ);
                i += 1;
            }
            continue;
        }
        if (cp == '!') {
            if (i + 1 < len && src[i + 1] == '=') {
                PUSH_SIMPLE(TK_BANGEQ);
                i += 2;
            } else {
                error_set(err, line,
                          "غیر متوقع `!` (نابرابری کے لیے `!=` استعمال کریں)");
                tokenvec_free(out);
                return false;
            }
            continue;
        }
        if (cp == '<') {
            if (i + 1 < len && src[i + 1] == '=') {
                PUSH_SIMPLE(TK_LE);
                i += 2;
            } else {
                PUSH_SIMPLE(TK_LT);
                i += 1;
            }
            continue;
        }
        if (cp == '>') {
            if (i + 1 < len && src[i + 1] == '=') {
                PUSH_SIMPLE(TK_GE);
                i += 2;
            } else {
                PUSH_SIMPLE(TK_GT);
                i += 1;
            }
            continue;
        }
        if (cp == ':') { PUSH_SIMPLE(TK_COLON); i += n; continue; }
        if (cp == '(') { PUSH_SIMPLE(TK_LPAREN); i += n; continue; }
        if (cp == ')') { PUSH_SIMPLE(TK_RPAREN); i += n; continue; }
        if (cp == ',') { PUSH_SIMPLE(TK_COMMA); i += n; continue; }
        if (cp == ';') { PUSH_SIMPLE(TK_SEMI); i += n; continue; }

        if (is_word_start(cp)) {
            size_t start = i;
            while (i < len) {
                uint32_t ch;
                size_t clen = utf8_decode(src, len, i, &ch);
                if (!is_word_continue(ch)) {
                    break;
                }
                i += clen;
            }
            char *word = arena_strndup(arena, src + start, i - start);

            /* Cell-shaped means: one or more ASCII letters, followed by one
             * or more ASCII digits, and nothing else. */
            size_t ascii_letters = 0;
            while ((word[ascii_letters] >= 'A' && word[ascii_letters] <= 'Z') ||
                   (word[ascii_letters] >= 'a' && word[ascii_letters] <= 'z')) {
                ascii_letters++;
            }
            size_t ascii_digits = 0;
            while (word[ascii_letters + ascii_digits] >= '0' &&
                   word[ascii_letters + ascii_digits] <= '9') {
                ascii_digits++;
            }
            bool cell_shaped = ascii_letters > 0 && ascii_digits > 0 &&
                               ascii_letters + ascii_digits == strlen(word);
            if (cell_shaped) {
                bool valid = false;
                unsigned col = 0;
                unsigned row = 0;
                if (ascii_letters == 1 && ascii_digits <= 2) {
                    char upper = (char)toupper((unsigned char)word[0]);
                    if (upper >= 'A' && upper <= 'H') {
                        char row_text[3] = {word[1], word[2] ? word[2] : '\0', '\0'};
                        long parsed = strtol(row_text, NULL, 10);
                        if (parsed >= 1 && parsed <= 99) {
                            col = (unsigned)(upper - 'A');
                            row = (unsigned)(parsed - 1);
                            valid = true;
                        }
                    }
                }
                if (!valid) {
                    error_set(err, line,
                              "غلط سیل حوالہ `%s` (کالم A-H، قطاریں 1-99)",
                              word);
                    tokenvec_free(out);
                    return false;
                }
                Token t = {0};
                t.kind = TK_CELL;
                t.line = line;
                t.col = col;
                t.row = row;
                tokenvec_push(out, t);
                continue;
            }

            TokKind kind = TK_IDENT;
            if (strcmp(word, "دکھائیں") == 0) kind = TK_SHOW;
            else if (strcmp(word, "گرڈ") == 0) kind = TK_GRID;
            else if (strcmp(word, "سچ") == 0) kind = TK_BOOL;
            else if (strcmp(word, "جھوٹ") == 0) kind = TK_BOOL;
            else if (strcmp(word, "خالی") == 0) kind = TK_EMPTY;
            else if (strcmp(word, "اگر") == 0) kind = TK_IF;
            else if (strcmp(word, "تو") == 0) kind = TK_THEN;
            else if (strcmp(word, "ورنہ") == 0) kind = TK_ELSE;
            else if (strcmp(word, "رکھو") == 0) kind = TK_LET;
            else if (strcmp(word, "بدلو") == 0) kind = TK_SET;
            else if (strcmp(word, "جبکہ") == 0) kind = TK_WHILE;
            else if (strcmp(word, "فنکشن") == 0) kind = TK_FUNCTION;
            else if (strcmp(word, "واپس") == 0) kind = TK_RETURN;
            else if (strcmp(word, "اختتام") == 0) kind = TK_END;
            Token t = {0};
            t.kind = kind;
            t.line = line;
            if (kind == TK_BOOL) {
                t.boolean = strcmp(word, "سچ") == 0;
            } else if (kind == TK_IDENT) {
                t.text = word;
            }
            tokenvec_push(out, t);
            continue;
        }

        {
            MesaString ch;
            mesa_string_init(&ch);
            mesa_string_append_n(&ch, src + i, n);
            error_set(err, line, "غیر متوقع حرف `%s`", ch.data);
            mesa_string_free(&ch);
            tokenvec_free(out);
            return false;
        }
    }

    Token eof = {0};
    eof.kind = TK_EOF;
    eof.line = out->count ? out->items[out->count - 1].line : 1;
    tokenvec_push(out, eof);
#undef PUSH_SIMPLE
    return true;
}

/* =========================================================================
 * AST
 * ====================================================================== */

typedef enum ExprKind {
    EX_NUM, EX_TEXT, EX_BOOL, EX_EMPTY, EX_CELL, EX_RANGE,
    EX_UNARY, EX_BINARY, EX_CALL, EX_VAR
} ExprKind;

typedef struct Expr Expr;
typedef struct Stmt Stmt;

struct Expr {
    ExprKind kind;
    size_t line;
    union {
        double number;
        char *text;
        bool boolean;
        struct { unsigned char col; unsigned char row; } cell;
        struct { unsigned char c1; unsigned char r1;
                 unsigned char c2; unsigned char r2; } range;
        struct { Expr *rhs; } unary;
        struct { MesaBinaryOp op; Expr *lhs; Expr *rhs; } binary;
        struct { char *name; Expr **args; size_t nargs; } call;
        struct { char *name; } var;
    } as;
};

typedef struct FunctionDef {
    char *name;
    char **params;
    size_t param_count;
    Stmt **body;
    size_t body_count;
    size_t line;
} FunctionDef;

typedef enum StmtKind {
    ST_ASSIGN, ST_SHOW, ST_GRID, ST_LET, ST_SET, ST_IF, ST_WHILE,
    ST_FUNCTION, ST_RETURN
} StmtKind;

struct Stmt {
    StmtKind kind;
    size_t line;
    union {
        struct { unsigned char col; unsigned char row; Expr *expr; } assign;
        struct { Expr *expr; } show;
        struct { char *name; Expr *expr; } var;
        struct { Expr *cond; Stmt **then_body; size_t then_count;
                 Stmt **else_body; size_t else_count; } ifs;
        struct { Expr *cond; Stmt **body; size_t body_count; } whiles;
        FunctionDef function;
        struct { Expr *expr; } ret;
    } as;
};

typedef struct StmtVec {
    Stmt **items;
    size_t count;
    size_t cap;
} StmtVec;

static void stmtvec_push(StmtVec *vec, Stmt *stmt) {
    if (vec->count == vec->cap) {
        vec->cap = vec->cap ? vec->cap * 2 : 16;
        vec->items = xrealloc(vec->items, vec->cap * sizeof(*vec->items));
    }
    vec->items[vec->count++] = stmt;
}

typedef struct ExprVec {
    Expr **items;
    size_t count;
    size_t cap;
} ExprVec;

static void exprvec_push(ExprVec *vec, Expr *expr) {
    if (vec->count == vec->cap) {
        vec->cap = vec->cap ? vec->cap * 2 : 8;
        vec->items = xrealloc(vec->items, vec->cap * sizeof(*vec->items));
    }
    vec->items[vec->count++] = expr;
}

typedef struct Program {
    Arena arena;
    Stmt **stmts;
    size_t stmt_count;
} Program;

static void program_free(Program *program) {
    arena_free(&program->arena);
    program->stmts = NULL;
    program->stmt_count = 0;
}

/* =========================================================================
 * Parser
 * ====================================================================== */

typedef struct Parser {
    Token *tokens;
    size_t count;
    size_t pos;
    Arena *arena;
    MesaError *err;
} Parser;

static Token *peek_token(Parser *p) {
    return &p->tokens[p->pos];
}

static size_t peek_line(Parser *p) {
    return peek_token(p)->line;
}

static Token take_token(Parser *p) {
    Token t = *peek_token(p);
    if (p->pos + 1 < p->count) {
        p->pos++;
    }
    return t;
}

static bool eat_token(Parser *p, TokKind kind) {
    if (peek_token(p)->kind == kind) {
        take_token(p);
        return true;
    }
    return false;
}

static void describe_token(const Token *t, MesaString *out) {
    switch (t->kind) {
        case TK_NUM: {
            char *n = mesa_format_number(t->number);
            mesa_string_appendf(out, "عدد %s", n);
            free(n);
            break;
        }
        case TK_TEXT: mesa_string_append(out, "متنی لٹرل"); break;
        case TK_BOOL: mesa_string_appendf(out, "بولین %s", mesa_bool_word(t->boolean)); break;
        case TK_EMPTY: mesa_string_append(out, "`خالی`"); break;
        case TK_CELL: {
            char name[8];
            snprintf(name, sizeof(name), "%c%u", 'A' + t->col, t->row + 1);
            mesa_string_appendf(out, "سیل %s", name);
            break;
        }
        case TK_IDENT: mesa_string_appendf(out, "شناخت `%s`", t->text); break;
        case TK_PLUS: mesa_string_append(out, "`+`"); break;
        case TK_MINUS: mesa_string_append(out, "`-`"); break;
        case TK_STAR: mesa_string_append(out, "`*`"); break;
        case TK_SLASH: mesa_string_append(out, "`/`"); break;
        case TK_PERCENT: mesa_string_append(out, "`%`"); break;
        case TK_EQEQ: mesa_string_append(out, "`==`"); break;
        case TK_BANGEQ: mesa_string_append(out, "`!=`"); break;
        case TK_LT: mesa_string_append(out, "`<`"); break;
        case TK_LE: mesa_string_append(out, "`<=`"); break;
        case TK_GT: mesa_string_append(out, "`>`"); break;
        case TK_GE: mesa_string_append(out, "`>=`"); break;
        case TK_EQ: mesa_string_append(out, "`=`"); break;
        case TK_COLON: mesa_string_append(out, "`:`"); break;
        case TK_LPAREN: mesa_string_append(out, "`(`"); break;
        case TK_RPAREN: mesa_string_append(out, "`)`"); break;
        case TK_COMMA: mesa_string_append(out, "`,`"); break;
        case TK_SHOW: mesa_string_append(out, "`دکھائیں`"); break;
        case TK_GRID: mesa_string_append(out, "`گرڈ`"); break;
        case TK_IF: mesa_string_append(out, "`اگر`"); break;
        case TK_THEN: mesa_string_append(out, "`تو`"); break;
        case TK_ELSE: mesa_string_append(out, "`ورنہ`"); break;
        case TK_LET: mesa_string_append(out, "`رکھو`"); break;
        case TK_SET: mesa_string_append(out, "`بدلو`"); break;
        case TK_WHILE: mesa_string_append(out, "`جبکہ`"); break;
        case TK_FUNCTION: mesa_string_append(out, "`فنکشن`"); break;
        case TK_RETURN: mesa_string_append(out, "`واپس`"); break;
        case TK_END: mesa_string_append(out, "`اختتام`"); break;
        case TK_NEWLINE: mesa_string_append(out, "نئی سطر"); break;
        case TK_SEMI: mesa_string_append(out, "`;`"); break;
        case TK_EOF: mesa_string_append(out, "ماخذ کا اختتام"); break;
    }
}

static void perr(Parser *p, const char *fmt, ...) {
    if (p->err->message) {
        return;
    }
    va_list ap;
    va_list copy;
    va_start(ap, fmt);
    va_copy(copy, ap);
    int need = vsnprintf(NULL, 0, fmt, copy);
    va_end(copy);
    if (need < 0) {
        p->err->message = xstrdup("نحوی خطا");
    } else {
        p->err->message = xmalloc((size_t)need + 1);
        vsnprintf(p->err->message, (size_t)need + 1, fmt, ap);
    }
    va_end(ap);
    p->err->line = peek_line(p);
}

static void perr_tok(Parser *p, const char *prefix, const char *suffix) {
    if (p->err->message) {
        return;
    }
    MesaString desc;
    mesa_string_init(&desc);
    describe_token(peek_token(p), &desc);
    perr(p, "%s%s%s", prefix, desc.data, suffix);
    mesa_string_free(&desc);
}

static Expr *new_expr(Parser *p, ExprKind kind, size_t line) {
    Expr *e = arena_alloc(p->arena, sizeof(*e));
    e->kind = kind;
    e->line = line;
    return e;
}

static Stmt *new_stmt(Parser *p, StmtKind kind, size_t line) {
    Stmt *s = arena_alloc(p->arena, sizeof(*s));
    s->kind = kind;
    s->line = line;
    return s;
}

static bool parse_expr(Parser *p, Expr **out);
static bool parse_block(Parser *p, const TokKind *stops, size_t stop_count,
                        Stmt ***out_items, size_t *out_count);

static bool at_stop(Parser *p, const TokKind *stops, size_t stop_count) {
    for (size_t i = 0; i < stop_count; i++) {
        if (peek_token(p)->kind == stops[i]) {
            return true;
        }
    }
    return false;
}

static void skip_separators(Parser *p) {
    while (peek_token(p)->kind == TK_NEWLINE ||
           peek_token(p)->kind == TK_SEMI) {
        take_token(p);
    }
}

static bool parse_ident(Parser *p, const char *context, char **out) {
    if (peek_token(p)->kind != TK_IDENT) {
        MesaString msg;
        mesa_string_init(&msg);
        mesa_string_appendf(&msg, "%s کے لیے نام درکار، ملا ", context);
        describe_token(peek_token(p), &msg);
        perr(p, "%s", msg.data ? msg.data : "");
        mesa_string_free(&msg);
        return false;
    }
    *out = take_token(p).text;
    return true;
}

static bool parse_cell_ref(Parser *p, const char *context, unsigned char *col,
                           unsigned char *row) {
    if (peek_token(p)->kind != TK_CELL) {
        MesaString msg;
        mesa_string_init(&msg);
        mesa_string_appendf(&msg,
                            "%s کے لیے A1 جیسا سیل حوالہ درکار، ملا ",
                            context);
        describe_token(peek_token(p), &msg);
        perr(p, "%s", msg.data ? msg.data : "");
        mesa_string_free(&msg);
        return false;
    }
    Token t = take_token(p);
    *col = (unsigned char)t.col;
    *row = (unsigned char)t.row;
    return true;
}

/* Argument list after the opening '(' has already been consumed. */
static bool parse_call_args(Parser *p, Expr ***out_args, size_t *out_count) {
    ExprVec vec = {0};
    if (!eat_token(p, TK_RPAREN)) {
        for (;;) {
            Expr *arg = NULL;
            if (!parse_expr(p, &arg)) {
                free(vec.items);
                return false;
            }
            exprvec_push(&vec, arg);
            if (eat_token(p, TK_COMMA)) {
                continue;
            }
            if (eat_token(p, TK_RPAREN)) {
                break;
            }
            perr(p, "فنکشن کال میں `,` یا `)` درکار ہے");
            free(vec.items);
            return false;
        }
    }
    Expr **args = vec.count ? arena_alloc(p->arena, vec.count * sizeof(*args))
                            : NULL;
    if (vec.count) {
        memcpy(args, vec.items, vec.count * sizeof(*args));
    }
    free(vec.items);
    *out_args = args;
    *out_count = vec.count;
    return true;
}

static bool parse_primary(Parser *p, Expr **out) {
    Token *t = peek_token(p);
    size_t line = t->line;
    switch (t->kind) {
        case TK_NUM: {
            Expr *e = new_expr(p, EX_NUM, line);
            e->as.number = take_token(p).number;
            *out = e;
            return true;
        }
        case TK_TEXT: {
            Expr *e = new_expr(p, EX_TEXT, line);
            e->as.text = take_token(p).text;
            *out = e;
            return true;
        }
        case TK_BOOL: {
            Expr *e = new_expr(p, EX_BOOL, line);
            e->as.boolean = take_token(p).boolean;
            *out = e;
            return true;
        }
        case TK_EMPTY: {
            take_token(p);
            *out = new_expr(p, EX_EMPTY, line);
            return true;
        }
        case TK_IF: {
            take_token(p);
            if (eat_token(p, TK_LPAREN)) {
                Expr *e = new_expr(p, EX_CALL, line);
                e->as.call.name = arena_strdup(p->arena, "اگر");
                if (!parse_call_args(p, &e->as.call.args, &e->as.call.nargs)) {
                    return false;
                }
                *out = e;
                return true;
            }
            Expr *condition = NULL;
            if (!parse_expr(p, &condition)) return false;
            if (!eat_token(p, TK_THEN)) {
                perr(p, "`اگر` کے بعد `تو` درکار ہے");
                return false;
            }
            Expr *then_expr = NULL;
            if (!parse_expr(p, &then_expr)) return false;
            if (!eat_token(p, TK_ELSE)) {
                perr(p, "`تو` کے بعد `ورنہ` درکار ہے");
                return false;
            }
            Expr *else_expr = NULL;
            if (!parse_expr(p, &else_expr)) return false;
            Expr *e = new_expr(p, EX_CALL, line);
            e->as.call.name = arena_strdup(p->arena, "اگر");
            Expr **args = arena_alloc(p->arena, 3 * sizeof(*args));
            args[0] = condition;
            args[1] = then_expr;
            args[2] = else_expr;
            e->as.call.args = args;
            e->as.call.nargs = 3;
            *out = e;
            return true;
        }
        case TK_CELL: {
            Token first = take_token(p);
            if (eat_token(p, TK_COLON)) {
                unsigned char end_col = 0, end_row = 0;
                if (!parse_cell_ref(p, "رینج کا اختتام", &end_col, &end_row)) {
                    return false;
                }
                Expr *e = new_expr(p, EX_RANGE, line);
                e->as.range.c1 = (unsigned char)first.col;
                e->as.range.r1 = (unsigned char)first.row;
                e->as.range.c2 = end_col;
                e->as.range.r2 = end_row;
                *out = e;
                return true;
            }
            Expr *e = new_expr(p, EX_CELL, line);
            e->as.cell.col = (unsigned char)first.col;
            e->as.cell.row = (unsigned char)first.row;
            *out = e;
            return true;
        }
        case TK_IDENT: {
            Token first = take_token(p);
            if (eat_token(p, TK_LPAREN)) {
                Expr *e = new_expr(p, EX_CALL, line);
                e->as.call.name = first.text;
                if (!parse_call_args(p, &e->as.call.args, &e->as.call.nargs)) {
                    return false;
                }
                *out = e;
                return true;
            }
            Expr *e = new_expr(p, EX_VAR, line);
            e->as.var.name = first.text;
            *out = e;
            return true;
        }
        case TK_LPAREN: {
            take_token(p);
            Expr *inner = NULL;
            if (!parse_expr(p, &inner)) return false;
            if (!eat_token(p, TK_RPAREN)) {
                perr(p, "گروپ بند کرنے کے لیے `)` درکار ہے");
                return false;
            }
            *out = inner;
            return true;
        }
        default:
            perr_tok(p, "اظہار درکار، ملا ", "");
            return false;
    }
}

static bool parse_unary(Parser *p, Expr **out) {
    if (peek_token(p)->kind == TK_MINUS) {
        size_t line = peek_line(p);
        take_token(p);
        Expr *rhs = NULL;
        if (!parse_unary(p, &rhs)) return false;
        Expr *e = new_expr(p, EX_UNARY, line);
        e->as.unary.rhs = rhs;
        *out = e;
        return true;
    }
    return parse_primary(p, out);
}

static bool peek_binary_op(TokKind kind, MesaBinaryOp *op) {
    switch (kind) {
        case TK_STAR: *op = MESA_OP_MUL; return true;
        case TK_SLASH: *op = MESA_OP_DIV; return true;
        case TK_PERCENT: *op = MESA_OP_MOD; return true;
        default: return false;
    }
}

static bool parse_multiplicative(Parser *p, Expr **out) {
    Expr *lhs = NULL;
    if (!parse_unary(p, &lhs)) return false;
    for (;;) {
        MesaBinaryOp op;
        if (!peek_binary_op(peek_token(p)->kind, &op)) break;
        size_t line = peek_line(p);
        take_token(p);
        Expr *rhs = NULL;
        if (!parse_unary(p, &rhs)) return false;
        Expr *e = new_expr(p, EX_BINARY, line);
        e->as.binary.op = op;
        e->as.binary.lhs = lhs;
        e->as.binary.rhs = rhs;
        lhs = e;
    }
    *out = lhs;
    return true;
}

static bool parse_additive(Parser *p, Expr **out) {
    Expr *lhs = NULL;
    if (!parse_multiplicative(p, &lhs)) return false;
    for (;;) {
        TokKind k = peek_token(p)->kind;
        MesaBinaryOp op;
        if (k == TK_PLUS) op = MESA_OP_ADD;
        else if (k == TK_MINUS) op = MESA_OP_SUB;
        else break;
        size_t line = peek_line(p);
        take_token(p);
        Expr *rhs = NULL;
        if (!parse_multiplicative(p, &rhs)) return false;
        Expr *e = new_expr(p, EX_BINARY, line);
        e->as.binary.op = op;
        e->as.binary.lhs = lhs;
        e->as.binary.rhs = rhs;
        lhs = e;
    }
    *out = lhs;
    return true;
}

static bool comparison_op(TokKind k, MesaBinaryOp *op) {
    switch (k) {
        case TK_EQEQ: *op = MESA_OP_EQ; return true;
        case TK_BANGEQ: *op = MESA_OP_NE; return true;
        case TK_LT: *op = MESA_OP_LT; return true;
        case TK_LE: *op = MESA_OP_LE; return true;
        case TK_GT: *op = MESA_OP_GT; return true;
        case TK_GE: *op = MESA_OP_GE; return true;
        default: return false;
    }
}

static bool parse_expr(Parser *p, Expr **out) {
    Expr *lhs = NULL;
    if (!parse_additive(p, &lhs)) return false;
    for (;;) {
        MesaBinaryOp op;
        if (!comparison_op(peek_token(p)->kind, &op)) break;
        size_t line = peek_line(p);
        take_token(p);
        Expr *rhs = NULL;
        if (!parse_additive(p, &rhs)) return false;
        Expr *e = new_expr(p, EX_BINARY, line);
        e->as.binary.op = op;
        e->as.binary.lhs = lhs;
        e->as.binary.rhs = rhs;
        lhs = e;
    }
    *out = lhs;
    return true;
}

static bool parse_if_statement(Parser *p, Stmt **out) {
    size_t line = peek_line(p);
    take_token(p);
    Expr *cond = NULL;
    if (!parse_expr(p, &cond)) return false;
    if (!eat_token(p, TK_THEN)) {
        perr(p, "`اگر` کی شرط کے بعد `تو` درکار ہے");
        return false;
    }
    TokKind stops1[2] = {TK_ELSE, TK_END};
    Stmt **then_body = NULL;
    size_t then_count = 0;
    if (!parse_block(p, stops1, 2, &then_body, &then_count)) return false;
    Stmt **else_body = NULL;
    size_t else_count = 0;
    if (eat_token(p, TK_ELSE)) {
        TokKind stops2[1] = {TK_END};
        if (!parse_block(p, stops2, 1, &else_body, &else_count)) return false;
    }
    if (!eat_token(p, TK_END)) {
        perr(p, "`اگر` کا بلاک بند کرنے کے لیے `اختتام` درکار ہے");
        return false;
    }
    Stmt *s = new_stmt(p, ST_IF, line);
    s->as.ifs.cond = cond;
    s->as.ifs.then_body = then_body;
    s->as.ifs.then_count = then_count;
    s->as.ifs.else_body = else_body;
    s->as.ifs.else_count = else_count;
    *out = s;
    return true;
}

static bool parse_while_statement(Parser *p, Stmt **out) {
    size_t line = peek_line(p);
    take_token(p);
    Expr *cond = NULL;
    if (!parse_expr(p, &cond)) return false;
    TokKind stops[1] = {TK_END};
    Stmt **body = NULL;
    size_t count = 0;
    if (!parse_block(p, stops, 1, &body, &count)) return false;
    if (!eat_token(p, TK_END)) {
        perr(p, "`جبکہ` کا بلاک بند کرنے کے لیے `اختتام` درکار ہے");
        return false;
    }
    Stmt *s = new_stmt(p, ST_WHILE, line);
    s->as.whiles.cond = cond;
    s->as.whiles.body = body;
    s->as.whiles.body_count = count;
    *out = s;
    return true;
}

static bool parse_function_statement(Parser *p, Stmt **out) {
    size_t line = peek_line(p);
    take_token(p);
    char *name = NULL;
    if (!parse_ident(p, "`فنکشن`", &name)) return false;
    if (!eat_token(p, TK_LPAREN)) {
        perr(p, "فنکشن کے نام کے بعد `(` درکار ہے");
        return false;
    }
    char **params = NULL;
    size_t param_count = 0;
    size_t param_cap = 0;
    if (!eat_token(p, TK_RPAREN)) {
        for (;;) {
            char *param = NULL;
            if (!parse_ident(p, "فنکشن پیرامیٹر", &param)) {
                free(params);
                return false;
            }
            if (param_count == param_cap) {
                param_cap = param_cap ? param_cap * 2 : 4;
                params = xrealloc(params, param_cap * sizeof(*params));
            }
            params[param_count++] = param;
            if (eat_token(p, TK_COMMA)) continue;
            if (eat_token(p, TK_RPAREN)) break;
            free(params);
            perr(p, "فنکشن پیرامیٹر میں `,` یا `)` درکار ہے");
            return false;
        }
    }
    TokKind stops[1] = {TK_END};
    Stmt **body = NULL;
    size_t body_count = 0;
    if (!parse_block(p, stops, 1, &body, &body_count)) {
        free(params);
        return false;
    }
    if (!eat_token(p, TK_END)) {
        free(params);
        perr(p, "فنکشن بند کرنے کے لیے `اختتام` درکار ہے");
        return false;
    }
    Stmt *s = new_stmt(p, ST_FUNCTION, line);
    s->as.function.name = name;
    if (param_count) {
        s->as.function.params = arena_alloc(p->arena,
                                            param_count * sizeof(*params));
        memcpy(s->as.function.params, params,
               param_count * sizeof(*params));
    }
    s->as.function.param_count = param_count;
    s->as.function.body = body;
    s->as.function.body_count = body_count;
    s->as.function.line = line;
    free(params);
    *out = s;
    return true;
}

static bool parse_statement(Parser *p, Stmt **out) {
    Token *t = peek_token(p);
    size_t line = t->line;
    switch (t->kind) {
        case TK_SHOW: {
            take_token(p);
            Expr *expr = NULL;
            if (!parse_expr(p, &expr)) return false;
            Stmt *s = new_stmt(p, ST_SHOW, line);
            s->as.show.expr = expr;
            *out = s;
            return true;
        }
        case TK_GRID:
            take_token(p);
            *out = new_stmt(p, ST_GRID, line);
            return true;
        case TK_CELL: {
            Token cell = take_token(p);
            if (!eat_token(p, TK_EQ)) {
                perr(p, "سیل حوالہ کے بعد `=` درکار ہے");
                return false;
            }
            Expr *expr = NULL;
            if (!parse_expr(p, &expr)) return false;
            Stmt *s = new_stmt(p, ST_ASSIGN, line);
            s->as.assign.col = (unsigned char)cell.col;
            s->as.assign.row = (unsigned char)cell.row;
            s->as.assign.expr = expr;
            *out = s;
            return true;
        }
        case TK_LET: {
            take_token(p);
            char *name = NULL;
            if (!parse_ident(p, "`رکھو`", &name)) return false;
            if (!eat_token(p, TK_EQ)) {
                perr(p, "متغیر کے نام کے بعد `=` درکار ہے");
                return false;
            }
            Expr *expr = NULL;
            if (!parse_expr(p, &expr)) return false;
            Stmt *s = new_stmt(p, ST_LET, line);
            s->as.var.name = name;
            s->as.var.expr = expr;
            *out = s;
            return true;
        }
        case TK_SET: {
            take_token(p);
            char *name = NULL;
            if (!parse_ident(p, "`بدلو`", &name)) return false;
            if (!eat_token(p, TK_EQ)) {
                perr(p, "متغیر کے نام کے بعد `=` درکار ہے");
                return false;
            }
            Expr *expr = NULL;
            if (!parse_expr(p, &expr)) return false;
            Stmt *s = new_stmt(p, ST_SET, line);
            s->as.var.name = name;
            s->as.var.expr = expr;
            *out = s;
            return true;
        }
        case TK_IF:
            return parse_if_statement(p, out);
        case TK_WHILE:
            return parse_while_statement(p, out);
        case TK_FUNCTION:
            return parse_function_statement(p, out);
        case TK_RETURN: {
            take_token(p);
            Expr *expr = NULL;
            TokKind k = peek_token(p)->kind;
            if (k != TK_NEWLINE && k != TK_SEMI && k != TK_EOF &&
                k != TK_END && k != TK_ELSE) {
                if (!parse_expr(p, &expr)) return false;
            }
            Stmt *s = new_stmt(p, ST_RETURN, line);
            s->as.ret.expr = expr;
            *out = s;
            return true;
        }
        case TK_IDENT: {
            char *name = take_token(p).text;
            if (eat_token(p, TK_EQ)) {
                Expr *expr = NULL;
                if (!parse_expr(p, &expr)) return false;
                Stmt *s = new_stmt(p, ST_SET, line);
                s->as.var.name = name;
                s->as.var.expr = expr;
                *out = s;
                return true;
            }
            perr(p, "`%s` کے لیے `=` یا فنکشن کال درکار ہے", name);
            return false;
        }
        default:
            perr_tok(p,
                     "بیان درکار (سیل/متغیر تفویض، دکھائیں، گرڈ، اگر، جبکہ، فنکشن، واپس)، ملا ",
                     "");
            return false;
    }
}

static bool parse_block(Parser *p, const TokKind *stops, size_t stop_count,
                        Stmt ***out_items, size_t *out_count) {
    StmtVec vec = {0};
    for (;;) {
        skip_separators(p);
        if (peek_token(p)->kind == TK_EOF ||
            at_stop(p, stops, stop_count)) {
            break;
        }
        Stmt *stmt = NULL;
        if (!parse_statement(p, &stmt)) {
            free(vec.items);
            return false;
        }
        stmtvec_push(&vec, stmt);
        TokKind k = peek_token(p)->kind;
        if (k == TK_NEWLINE || k == TK_SEMI || k == TK_EOF ||
            at_stop(p, stops, stop_count)) {
            continue;
        }
        perr_tok(p, "بیان کے بعد نئی سطر یا `;` درکار، ملا ", "");
        free(vec.items);
        return false;
    }
    Stmt **items = vec.count
                       ? arena_alloc(p->arena, vec.count * sizeof(*items))
                       : NULL;
    if (vec.count) {
        memcpy(items, vec.items, vec.count * sizeof(*items));
    }
    free(vec.items);
    *out_items = items;
    *out_count = vec.count;
    return true;
}

static bool parse_program(const char *source, Program *program, MesaError *err) {
    memset(program, 0, sizeof(*program));
    arena_init(&program->arena);
    TokenVec tokens;
    if (!tokenize(&program->arena, source, strlen(source), &tokens, err)) {
        arena_free(&program->arena);
        return false;
    }
    Parser parser = {
        .tokens = tokens.items,
        .count = tokens.count,
        .pos = 0,
        .arena = &program->arena,
        .err = err,
    };
    Stmt **items = NULL;
    size_t count = 0;
    if (!parse_block(&parser, NULL, 0, &items, &count)) {
        tokenvec_free(&tokens);
        arena_free(&program->arena);
        return false;
    }
    if (peek_token(&parser)->kind != TK_EOF) {
        perr_tok(&parser,
                 "غیر متوقع ",
                 " (بلاک بند کرنے کے لیے `اختتام` درکار ہے)");
        tokenvec_free(&tokens);
        arena_free(&program->arena);
        return false;
    }
    program->stmts = items;
    program->stmt_count = count;
    tokenvec_free(&tokens);
    return true;
}

/* =========================================================================
 * Values and display formatting
 * ====================================================================== */

const char *mesa_bool_word(bool value) {
    return value ? "سچ" : "جھوٹ";
}

char *mesa_format_number(double number) {
    char buffer[512];
    if (isnan(number)) {
        return xstrdup("NaN");
    }
    if (isinf(number)) {
        return xstrdup(number > 0 ? "Infinity" : "-Infinity");
    }
    if (number == trunc(number) && fabs(number) < 1e15) {
        snprintf(buffer, sizeof(buffer), "%lld", (long long)number);
        return xstrdup(buffer);
    }
    snprintf(buffer, sizeof(buffer), "%.6f", number);
    size_t len = strlen(buffer);
    while (len > 0 && buffer[len - 1] == '0') {
        buffer[--len] = '\0';
    }
    if (len > 0 && buffer[len - 1] == '.') {
        buffer[--len] = '\0';
    }
    if (strcmp(buffer, "-0") == 0) {
        return xstrdup("0");
    }
    return xstrdup(buffer);
}

bool mesa_is_literal_number(const char *text) {
    if (!text || !*text) {
        return false;
    }
    char *end = NULL;
    (void)strtod(text, &end);
    return end && end != text && *end == '\0';
}

static bool value_is_number(const MesaValue *value, double *out) {
    switch (value->kind) {
        case MESA_EMPTY: *out = 0.0; return true;
        case MESA_NUMBER: *out = value->number; return true;
        case MESA_BOOL: *out = value->boolean ? 1.0 : 0.0; return true;
        case MESA_TEXT: return false;
    }
    return false;
}

static MesaValue value_empty(void) {
    MesaValue v;
    memset(&v, 0, sizeof(v));
    v.kind = MESA_EMPTY;
    return v;
}

static MesaValue value_number(double number) {
    MesaValue v = value_empty();
    v.kind = MESA_NUMBER;
    v.number = number;
    return v;
}

static MesaValue value_bool(bool boolean) {
    MesaValue v = value_empty();
    v.kind = MESA_BOOL;
    v.boolean = boolean;
    return v;
}

static MesaValue value_text_take(char *text) {
    MesaValue v = value_empty();
    v.kind = MESA_TEXT;
    v.text = text;
    return v;
}

static MesaValue value_copy(const MesaValue *source) {
    MesaValue copy = *source;
    if (source->kind == MESA_TEXT && source->text) {
        copy.text = xstrdup(source->text);
    } else {
        copy.text = NULL;
    }
    return copy;
}

static void value_free(MesaValue *value) {
    if (value->kind == MESA_TEXT) {
        free(value->text);
    }
    value->text = NULL;
    value->kind = MESA_EMPTY;
    value->number = 0;
    value->boolean = false;
}

static char *format_value_dup(const MesaValue *value) {
    switch (value->kind) {
        case MESA_EMPTY: return xstrdup("");
        case MESA_NUMBER: return mesa_format_number(value->number);
        case MESA_BOOL: return xstrdup(mesa_bool_word(value->boolean));
        case MESA_TEXT: return xstrdup(value->text ? value->text : "");
    }
    return xstrdup("");
}

static bool value_truthy(const MesaValue *value) {
    switch (value->kind) {
        case MESA_EMPTY: return false;
        case MESA_NUMBER: return value->number != 0.0;
        case MESA_TEXT: return value->text && value->text[0] != '\0';
        case MESA_BOOL: return value->boolean;
    }
    return false;
}

static bool values_equal(const MesaValue *left, const MesaValue *right) {
    if (left->kind == MESA_TEXT && right->kind == MESA_TEXT) {
        return strcmp(left->text ? left->text : "",
                      right->text ? right->text : "") == 0;
    }
    if (left->kind == MESA_BOOL && right->kind == MESA_BOOL) {
        return left->boolean == right->boolean;
    }
    if (left->kind == MESA_TEXT || right->kind == MESA_TEXT) {
        return false;
    }
    if (left->kind == MESA_EMPTY && right->kind == MESA_EMPTY) {
        return true;
    }
    double a, b;
    if (!value_is_number(left, &a) || !value_is_number(right, &b)) {
        return false;
    }
    return a == b;
}

static char *cell_name(unsigned col, unsigned row) {
    char buffer[8];
    snprintf(buffer, sizeof(buffer), "%c%u", 'A' + col, row + 1);
    return xstrdup(buffer);
}

static bool builtin_arity(const char *name, size_t *arity) {
    if (strcmp(name, "رقم") == 0 || strcmp(name, "اوسط") == 0 ||
        strcmp(name, "کم") == 0 || strcmp(name, "زیادہ") == 0 ||
        strcmp(name, "گنتی") == 0) {
        *arity = 1;
        return true;
    }
    if (strcmp(name, "اگر") == 0) {
        *arity = 3;
        return true;
    }
    if (strcmp(name, "پڑھو") == 0) {
        *arity = 1;
        return true;
    }
    if (strcmp(name, "لکھو") == 0) {
        *arity = 2;
        return true;
    }
    return false;
}

/* =========================================================================
 * Expression rendering (formula source for the sheet API / GUI)
 * ====================================================================== */

static int expr_precedence(MesaBinaryOp op) {
    switch (op) {
        case MESA_OP_EQ: case MESA_OP_NE: case MESA_OP_LT:
        case MESA_OP_LE: case MESA_OP_GT: case MESA_OP_GE:
            return 1;
        case MESA_OP_ADD: case MESA_OP_SUB:
            return 2;
        case MESA_OP_MUL: case MESA_OP_DIV: case MESA_OP_MOD:
            return 3;
    }
    return 1;
}

static const char *binary_symbol(MesaBinaryOp op) {
    switch (op) {
        case MESA_OP_ADD: return "+";
        case MESA_OP_SUB: return "-";
        case MESA_OP_MUL: return "*";
        case MESA_OP_DIV: return "/";
        case MESA_OP_MOD: return "%";
        case MESA_OP_EQ: return "==";
        case MESA_OP_NE: return "!=";
        case MESA_OP_LT: return "<";
        case MESA_OP_LE: return "<=";
        case MESA_OP_GT: return ">";
        case MESA_OP_GE: return ">=";
    }
    return "?";
}

static void render_expr(const Expr *expr, MesaString *out, int parent_prec);

static void render_quoted_text(const char *text, MesaString *out) {
    mesa_string_append_char(out, '"');
    for (size_t i = 0; text && text[i]; i++) {
        if (text[i] == '\\' || text[i] == '"') {
            mesa_string_append_char(out, '\\');
        }
        mesa_string_append_char(out, text[i]);
    }
    mesa_string_append_char(out, '"');
}

static void render_expr(const Expr *expr, MesaString *out, int parent_prec) {
    if (!expr) {
        return;
    }
    switch (expr->kind) {
        case EX_NUM: {
            char *n = mesa_format_number(expr->as.number);
            mesa_string_append(out, n);
            free(n);
            break;
        }
        case EX_TEXT: render_quoted_text(expr->as.text, out); break;
        case EX_BOOL: mesa_string_append(out, mesa_bool_word(expr->as.boolean)); break;
        case EX_EMPTY: mesa_string_append(out, "خالی"); break;
        case EX_CELL: {
            char *name = cell_name(expr->as.cell.col, expr->as.cell.row);
            mesa_string_append(out, name);
            free(name);
            break;
        }
        case EX_RANGE: {
            char *a = cell_name(expr->as.range.c1, expr->as.range.r1);
            char *b = cell_name(expr->as.range.c2, expr->as.range.r2);
            mesa_string_appendf(out, "%s:%s", a, b);
            free(a);
            free(b);
            break;
        }
        case EX_UNARY: {
            mesa_string_append_char(out, '-');
            render_expr(expr->as.unary.rhs, out, 4);
            break;
        }
        case EX_BINARY: {
            int prec = expr_precedence(expr->as.binary.op);
            MesaString inner;
            mesa_string_init(&inner);
            render_expr(expr->as.binary.lhs, &inner, prec);
            mesa_string_append_char(&inner, ' ');
            mesa_string_append(&inner, binary_symbol(expr->as.binary.op));
            mesa_string_append_char(&inner, ' ');
            render_expr(expr->as.binary.rhs, &inner, prec + 1);
            if (prec < parent_prec) {
                mesa_string_append_char(out, '(');
                mesa_string_append_n(out, inner.data, inner.len);
                mesa_string_append_char(out, ')');
            } else {
                mesa_string_append_n(out, inner.data, inner.len);
            }
            mesa_string_free(&inner);
            break;
        }
        case EX_CALL: {
            mesa_string_append(out, expr->as.call.name);
            mesa_string_append_char(out, '(');
            for (size_t i = 0; i < expr->as.call.nargs; i++) {
                if (i) mesa_string_append(out, ", ");
                render_expr(expr->as.call.args[i], out, 0);
            }
            mesa_string_append_char(out, ')');
            break;
        }
        case EX_VAR: mesa_string_append(out, expr->as.var.name); break;
    }
}

static char *render_expr_dup(const Expr *expr) {
    MesaString out;
    mesa_string_init(&out);
    render_expr(expr, &out, 0);
    return mesa_string_take(&out);
}

static bool expr_is_literal(const Expr *expr) {
    return expr->kind == EX_NUM || expr->kind == EX_TEXT ||
           expr->kind == EX_BOOL || expr->kind == EX_EMPTY;
}

/* =========================================================================
 * Evaluator state
 * ====================================================================== */

#define MESA_CELL_COUNT (8u * 99u)
#define MESA_MAX_CALL_DEPTH 256u
#define MESA_MAX_LOOP_ITERATIONS 1000000u

typedef struct Binding {
    const char *name;
    MesaValue value;
} Binding;

typedef struct Scope {
    Binding *items;
    size_t count;
    size_t cap;
} Scope;

typedef struct FunctionEntry {
    FunctionDef *def;
    struct FunctionEntry *next;
} FunctionEntry;

typedef struct Engine {
    Expr *cells[MESA_CELL_COUNT];
    bool cached[MESA_CELL_COUNT];
    MesaValue cache[MESA_CELL_COUNT];
    int stack[MESA_CELL_COUNT];
    size_t stack_count;
    FunctionEntry *functions;
    FunctionEntry *functions_tail;
    Scope globals;
    Scope frames[MESA_MAX_CALL_DEPTH];
    size_t frame_count;
    char **out_lines;
    size_t out_count;
    size_t out_cap;
    MesaShowView *shows;
    size_t show_count;
    size_t show_cap;
} Engine;

static void scope_clear(Scope *scope) {
    for (size_t i = 0; i < scope->count; i++) {
        value_free(&scope->items[i].value);
    }
    free(scope->items);
    scope->items = NULL;
    scope->count = 0;
    scope->cap = 0;
}

static MesaValue *scope_find(Scope *scope, const char *name) {
    for (size_t i = 0; i < scope->count; i++) {
        if (strcmp(scope->items[i].name, name) == 0) {
            return &scope->items[i].value;
        }
    }
    return NULL;
}

static void scope_put(Scope *scope, const char *name, MesaValue value) {
    MesaValue *existing = scope_find(scope, name);
    if (existing) {
        value_free(existing);
        *existing = value;
        return;
    }
    if (scope->count == scope->cap) {
        scope->cap = scope->cap ? scope->cap * 2 : 8;
        scope->items = xrealloc(scope->items, scope->cap * sizeof(*scope->items));
    }
    scope->items[scope->count].name = name;
    scope->items[scope->count].value = value;
    scope->count++;
}

static void engine_cache_clear(Engine *engine) {
    for (size_t i = 0; i < MESA_CELL_COUNT; i++) {
        if (engine->cached[i]) {
            value_free(&engine->cache[i]);
            engine->cached[i] = false;
        }
    }
}

static void engine_free(Engine *engine) {
    engine_cache_clear(engine);
    scope_clear(&engine->globals);
    for (size_t i = 0; i < engine->frame_count; i++) {
        scope_clear(&engine->frames[i]);
    }
    FunctionEntry *entry = engine->functions;
    while (entry) {
        FunctionEntry *next = entry->next;
        free(entry);
        entry = next;
    }
    for (size_t i = 0; i < engine->out_count; i++) {
        free(engine->out_lines[i]);
    }
    free(engine->out_lines);
    for (size_t i = 0; i < engine->show_count; i++) {
        free(engine->shows[i].name);
        free(engine->shows[i].display);
    }
    free(engine->shows);
    memset(engine, 0, sizeof(*engine));
}

static FunctionDef *engine_find_function(Engine *engine, const char *name) {
    for (FunctionEntry *entry = engine->functions; entry; entry = entry->next) {
        if (strcmp(entry->def->name, name) == 0) {
            return entry->def;
        }
    }
    return NULL;
}

static void engine_push_out_line(Engine *engine, char *line) {
    if (engine->out_count == engine->out_cap) {
        engine->out_cap = engine->out_cap ? engine->out_cap * 2 : 16;
        engine->out_lines =
            xrealloc(engine->out_lines, engine->out_cap * sizeof(*engine->out_lines));
    }
    engine->out_lines[engine->out_count++] = line;
}

static void engine_push_show(Engine *engine, const char *name,
                             const char *display) {
    if (engine->show_count == engine->show_cap) {
        engine->show_cap = engine->show_cap ? engine->show_cap * 2 : 8;
        engine->shows =
            xrealloc(engine->shows, engine->show_cap * sizeof(*engine->shows));
    }
    engine->shows[engine->show_count].name = xstrdup(name);
    engine->shows[engine->show_count].display = xstrdup(display);
    engine->show_count++;
}

/* =========================================================================
 * Static validation
 * ====================================================================== */

static bool validate_expr(Engine *engine, const Expr *expr, MesaError *err);
static bool validate_block(Engine *engine, Stmt **stmts, size_t count,
                           MesaError *err);

static bool validate_expr(Engine *engine, const Expr *expr, MesaError *err) {
    switch (expr->kind) {
        case EX_RANGE:
            if (expr->as.range.c1 > expr->as.range.c2 ||
                expr->as.range.r1 > expr->as.range.r2) {
                char *a = cell_name(expr->as.range.c1, expr->as.range.r1);
                char *b = cell_name(expr->as.range.c2, expr->as.range.r2);
                error_set(err, expr->line,
                          "الٹی رینج %s:%s (آغاز اختتام کے اوپر-بائیں ہونا چاہیے)",
                          a, b);
                free(a);
                free(b);
                return false;
            }
            return true;
        case EX_UNARY:
            if (expr->as.unary.rhs->kind == EX_TEXT) {
                return error_set(err, expr->line,
                                 "متن کی قدر حساب میں استعمال نہیں ہو سکتی");
            }
            return validate_expr(engine, expr->as.unary.rhs, err);
        case EX_BINARY: {
            MesaBinaryOp op = expr->as.binary.op;
            bool arithmetic = op == MESA_OP_ADD || op == MESA_OP_SUB ||
                              op == MESA_OP_MUL || op == MESA_OP_DIV ||
                              op == MESA_OP_MOD;
            if (arithmetic &&
                (expr->as.binary.lhs->kind == EX_TEXT ||
                 expr->as.binary.rhs->kind == EX_TEXT)) {
                return error_set(err, expr->line,
                                 "متن کی قدر حساب میں استعمال نہیں ہو سکتی");
            }
            if (!validate_expr(engine, expr->as.binary.lhs, err)) return false;
            return validate_expr(engine, expr->as.binary.rhs, err);
        }
        case EX_CALL: {
            size_t arity = 0;
            if (!builtin_arity(expr->as.call.name, &arity)) {
                FunctionDef *def = engine_find_function(engine,
                                                        expr->as.call.name);
                if (!def) {
                    return error_set(err, expr->line,
                                     "نامعلوم فنکشن `%s`",
                                     expr->as.call.name);
                }
                arity = def->param_count;
            }
            if (expr->as.call.nargs != arity) {
                return error_set(
                    err, expr->line,
                    "فنکشن `%s` کو %zu دلیل درکار، ملیں %zu",
                    expr->as.call.name, arity, expr->as.call.nargs);
            }
            for (size_t i = 0; i < expr->as.call.nargs; i++) {
                if (!validate_expr(engine, expr->as.call.args[i], err)) {
                    return false;
                }
            }
            return true;
        }
        case EX_VAR:
        case EX_NUM:
        case EX_TEXT:
        case EX_BOOL:
        case EX_EMPTY:
        case EX_CELL:
            return true;
    }
    return true;
}

static bool validate_stmt(Engine *engine, const Stmt *stmt, MesaError *err) {
    switch (stmt->kind) {
        case ST_ASSIGN: return validate_expr(engine, stmt->as.assign.expr, err);
        case ST_SHOW: return validate_expr(engine, stmt->as.show.expr, err);
        case ST_LET:
        case ST_SET: return validate_expr(engine, stmt->as.var.expr, err);
        case ST_GRID:
        case ST_FUNCTION: return true;
        case ST_IF:
            if (!validate_expr(engine, stmt->as.ifs.cond, err)) return false;
            if (!validate_block(engine, stmt->as.ifs.then_body,
                                stmt->as.ifs.then_count, err)) {
                return false;
            }
            return validate_block(engine, stmt->as.ifs.else_body,
                                  stmt->as.ifs.else_count, err);
        case ST_WHILE:
            if (!validate_expr(engine, stmt->as.whiles.cond, err)) return false;
            return validate_block(engine, stmt->as.whiles.body,
                                  stmt->as.whiles.body_count, err);
        case ST_RETURN:
            return !stmt->as.ret.expr ||
                   validate_expr(engine, stmt->as.ret.expr, err);
    }
    return true;
}

static bool validate_block(Engine *engine, Stmt **stmts, size_t count,
                           MesaError *err) {
    for (size_t i = 0; i < count; i++) {
        if (!validate_stmt(engine, stmts[i], err)) {
            return false;
        }
    }
    return true;
}

/* Register every top-level function before execution. */
static bool install_functions(Engine *engine, const Program *program,
                              MesaError *err) {
    for (size_t i = 0; i < program->stmt_count; i++) {
        Stmt *stmt = program->stmts[i];
        if (stmt->kind != ST_FUNCTION) continue;
        FunctionDef *def = (FunctionDef *)&stmt->as.function;
        size_t ignored;
        if (builtin_arity(def->name, &ignored)) {
            return error_set(err, def->line,
                             "`%s` پہلے سے بلٹ اِن فنکشن ہے", def->name);
        }
        if (engine_find_function(engine, def->name)) {
            return error_set(err, def->line,
                             "فنکشن `%s` پہلے سے موجود ہے", def->name);
        }
        for (size_t a = 0; a < def->param_count; a++) {
            for (size_t b = 0; b < a; b++) {
                if (strcmp(def->params[a], def->params[b]) == 0) {
                    return error_set(
                        err, def->line,
                        "فنکشن `%s` میں پیرامیٹر `%s` دہرایا گیا",
                        def->name, def->params[a]);
                }
            }
        }
        FunctionEntry *entry = xmalloc(sizeof(*entry));
        entry->def = def;
        entry->next = NULL;
        if (!engine->functions) {
            engine->functions = entry;
        } else {
            engine->functions_tail->next = entry;
        }
        engine->functions_tail = entry;
    }
    /* Validate bodies only after all top-level names are installed, so
     * mutually recursive functions and forward calls are accepted. */
    for (FunctionEntry *entry = engine->functions; entry; entry = entry->next) {
        if (!validate_block(engine, entry->def->body,
                            entry->def->body_count, err)) {
            return false;
        }
    }
    return true;
}

static bool engine_assign(Engine *engine, unsigned col, unsigned row,
                          const Expr *expr, MesaError *err) {
    if (!validate_expr(engine, expr, err)) {
        return false;
    }
    engine->cells[row * 8u + col] = (Expr *)expr;
    engine_cache_clear(engine);
    return true;
}

/* =========================================================================
 * Runtime evaluator
 * ====================================================================== */

static bool eval_expr(Engine *engine, const Expr *expr, MesaValue *out,
                      MesaError *err);
static bool call_user(Engine *engine, FunctionDef *def, Expr **args,
                      size_t nargs, size_t line, MesaValue *out,
                      MesaError *err);

typedef struct Flow {
    bool returning;
    MesaValue value;
} Flow;

static Flow flow_normal(void) {
    Flow flow;
    flow.returning = false;
    flow.value = value_empty();
    return flow;
}

static bool exec_block(Engine *engine, Stmt **stmts, size_t count, Flow *out,
                       MesaError *err);

static bool to_number(const MesaValue *value, size_t line, double *out,
                      MesaError *err) {
    if (value_is_number(value, out)) {
        return true;
    }
    char *display = format_value_dup(value);
    error_set(err, line,
              "متن کی قدر \"%s\" حساب میں استعمال نہیں ہو سکتی", display);
    free(display);
    return false;
}

static bool compare_values(const MesaValue *left, const MesaValue *right,
                           size_t line, int *ordering, MesaError *err) {
    if (left->kind == MESA_TEXT && right->kind == MESA_TEXT) {
        int cmp = strcmp(left->text ? left->text : "",
                         right->text ? right->text : "");
        *ordering = (cmp > 0) - (cmp < 0);
        return true;
    }
    if (left->kind == MESA_TEXT || right->kind == MESA_TEXT) {
        return error_set(err, line, "متن کا عدد سے موازنہ نہیں ہو سکتا");
    }
    double a = 0, b = 0;
    value_is_number(left, &a);
    value_is_number(right, &b);
    if (isnan(a) || isnan(b)) {
        return error_set(err, line, "اقدار کا موازنہ نہیں ہو سکتا");
    }
    *ordering = (a > b) - (a < b);
    return true;
}

static bool eval_binary(Engine *engine, MesaBinaryOp op, MesaValue *left,
                        MesaValue *right, size_t line, MesaValue *out,
                        MesaError *err) {
    (void)engine;
    bool ok = true;
    MesaValue result = value_empty();
    if (op == MESA_OP_ADD || op == MESA_OP_SUB || op == MESA_OP_MUL ||
        op == MESA_OP_DIV || op == MESA_OP_MOD) {
        double a, b;
        if (!to_number(left, line, &a, err) ||
            !to_number(right, line, &b, err)) {
            ok = false;
            goto done;
        }
        double number = 0;
        switch (op) {
            case MESA_OP_ADD: number = a + b; break;
            case MESA_OP_SUB: number = a - b; break;
            case MESA_OP_MUL: number = a * b; break;
            case MESA_OP_DIV:
                if (b == 0.0) {
                    error_set(err, line, "صفر سے تقسیم");
                    ok = false;
                    goto done;
                }
                number = a / b;
                break;
            case MESA_OP_MOD:
                if (b == 0.0) {
                    error_set(err, line, "صفر سے باقی");
                    ok = false;
                    goto done;
                }
                number = fmod(a, b);
                break;
            default: break;
        }
        result = value_number(number);
    } else if (op == MESA_OP_EQ || op == MESA_OP_NE) {
        bool equal = values_equal(left, right);
        result = value_bool(op == MESA_OP_EQ ? equal : !equal);
    } else {
        int ordering = 0;
        if (!compare_values(left, right, line, &ordering, err)) {
            ok = false;
            goto done;
        }
        bool answer = false;
        switch (op) {
            case MESA_OP_LT: answer = ordering < 0; break;
            case MESA_OP_LE: answer = ordering <= 0; break;
            case MESA_OP_GT: answer = ordering > 0; break;
            case MESA_OP_GE: answer = ordering >= 0; break;
            default: break;
        }
        result = value_bool(answer);
    }
done:
    value_free(left);
    value_free(right);
    if (!ok) return false;
    *out = result;
    return true;
}

static bool eval_ref(Engine *engine, unsigned col, unsigned row, size_t line,
                     MesaValue *out, MesaError *err) {
    size_t index = (size_t)row * 8u + col;
    if (engine->cached[index]) {
        *out = value_copy(&engine->cache[index]);
        return true;
    }
    for (size_t i = 0; i < engine->stack_count; i++) {
        if (engine->stack[i] == (int)index) {
            MesaString chain;
            mesa_string_init(&chain);
            mesa_string_append(&chain, "دائرہ وار حوالہ: ");
            for (size_t j = 0; j < engine->stack_count; j++) {
                int ref = engine->stack[j];
                char *name = cell_name((unsigned)(ref % 8),
                                        (unsigned)(ref / 8));
                mesa_string_append(&chain, name);
                mesa_string_append(&chain, " -> ");
                free(name);
            }
            char *name = cell_name(col, row);
            mesa_string_append(&chain, name);
            free(name);
            error_set(err, line, "%s", chain.data);
            mesa_string_free(&chain);
            return false;
        }
    }
    if (!engine->cells[index]) {
        *out = value_empty();
        return true;
    }
    engine->stack[engine->stack_count++] = (int)index;
    MesaValue value = value_empty();
    bool ok = eval_expr(engine, engine->cells[index], &value, err);
    engine->stack_count--;
    if (!ok) {
        return false;
    }
    engine->cache[index] = value_copy(&value);
    engine->cached[index] = true;
    *out = value;
    return true;
}

static bool collect_range(Engine *engine, const Expr *expr, const char *function,
                          size_t line, MesaValue **out_values, size_t *out_count,
                          MesaError *err) {
    MesaValue *values = NULL;
    size_t count = 0, cap = 0;
#define COLLECT_PUSH(value) \
    do { \
        if (count == cap) { \
            cap = cap ? cap * 2 : 16; \
            values = xrealloc(values, cap * sizeof(*values)); \
        } \
        values[count++] = (value); \
    } while (0)
    if (expr->kind == EX_RANGE) {
        unsigned c1 = expr->as.range.c1, r1 = expr->as.range.r1;
        unsigned c2 = expr->as.range.c2, r2 = expr->as.range.r2;
        if (c1 > c2 || r1 > r2) {
            char *a = cell_name(c1, r1);
            char *b = cell_name(c2, r2);
            error_set(err, expr->line, "الٹی رینج %s:%s", a, b);
            free(a);
            free(b);
            return false;
        }
        for (unsigned row = r1; row <= r2; row++) {
            for (unsigned col = c1; col <= c2; col++) {
                MesaValue value = value_empty();
                if (!eval_ref(engine, col, row, expr->line, &value, err)) {
                    for (size_t k = 0; k < count; k++) value_free(&values[k]);
                    free(values);
                    return false;
                }
                COLLECT_PUSH(value);
            }
        }
    } else if (expr->kind == EX_CELL) {
        MesaValue value = value_empty();
        if (!eval_ref(engine, expr->as.cell.col, expr->as.cell.row, line,
                      &value, err)) {
            free(values);
            return false;
        }
        COLLECT_PUSH(value);
    } else {
        error_set(err, line, "%s کو A1:A5 جیسی سیل رینج درکار ہے",
                  function);
        return false;
    }
#undef COLLECT_PUSH
    *out_values = values;
    *out_count = count;
    return true;
}

static bool to_text_copy(const MesaValue *value, size_t line,
                         const char *context, char **out, MesaError *err) {
    if (value->kind == MESA_TEXT) {
        *out = xstrdup(value->text ? value->text : "");
        return true;
    }
    char *display = format_value_dup(value);
    error_set(err, line, "%s متن ہونا چاہیے، ملا \"%s\"", context, display);
    free(display);
    return false;
}

static bool eval_call(Engine *engine, const char *name, Expr **args,
                      size_t nargs, size_t line, MesaValue *out,
                      MesaError *err) {
    if (strcmp(name, "اگر") == 0) {
        if (nargs != 3) {
            return error_set(err, line, "اگر کو 3 دلائل درکار ہیں");
        }
        MesaValue condition = value_empty();
        if (!eval_expr(engine, args[0], &condition, err)) return false;
        bool chosen = value_truthy(&condition);
        value_free(&condition);
        return eval_expr(engine, chosen ? args[1] : args[2], out, err);
    }

    if (strcmp(name, "رقم") == 0 || strcmp(name, "اوسط") == 0 ||
        strcmp(name, "کم") == 0 || strcmp(name, "زیادہ") == 0 ||
        strcmp(name, "گنتی") == 0) {
        if (nargs != 1) {
            return error_set(err, line, "%s کو ٹھیک 1 دلیل درکار ہے", name);
        }
        MesaValue *values = NULL;
        size_t count = 0;
        if (!collect_range(engine, args[0], name, line, &values, &count,
                           err)) {
            return false;
        }
        double total = 0.0;
        size_t numbers = 0;
        bool has_minmax = false;
        double extreme = 0.0;
        bool is_sum = strcmp(name, "رقم") == 0;
        bool is_avg = strcmp(name, "اوسط") == 0;
        bool is_min = strcmp(name, "کم") == 0;
        bool is_max = strcmp(name, "زیادہ") == 0;
        bool is_count = strcmp(name, "گنتی") == 0;
        for (size_t i = 0; i < count; i++) {
            if (is_count) {
                if (values[i].kind == MESA_NUMBER) numbers++;
                continue;
            }
            double number;
            if (!value_is_number(&values[i], &number)) continue;
            if (is_sum || is_avg) {
                total += number;
                numbers++;
            } else if (is_min || is_max) {
                if (!has_minmax) {
                    extreme = number;
                    has_minmax = true;
                } else if (isnan(extreme)) {
                    /* A numeric operand replaces an earlier NaN so that
                     * minimum and maximum still prefer real numbers. */
                    extreme = number;
                } else if (!isnan(number) &&
                           (is_min ? number < extreme : number > extreme)) {
                    extreme = number;
                }
                numbers++;
            }
        }
        for (size_t i = 0; i < count; i++) value_free(&values[i]);
        free(values);
        if (is_sum) {
            *out = value_number(total);
            return true;
        }
        if (is_count) {
            *out = value_number((double)numbers);
            return true;
        }
        if (numbers == 0) {
            return error_set(err, line,
                             "%s کو رینج میں کوئی عددی سیل نہیں ملا", name);
        }
        if (is_avg) {
            *out = value_number(total / (double)numbers);
            return true;
        }
        *out = value_number(extreme);
        return true;
    }

    if (strcmp(name, "پڑھو") == 0) {
        if (nargs != 1) {
            return error_set(err, line, "پڑھو کو ٹھیک 1 دلیل درکار ہے");
        }
        MesaValue raw = value_empty();
        if (!eval_expr(engine, args[0], &raw, err)) return false;
        char *path = NULL;
        bool ok = to_text_copy(&raw, line, "فائل کا راستہ", &path, err);
        value_free(&raw);
        if (!ok) return false;
        char *text = NULL;
        size_t len = 0;
        char *io_error = NULL;
        if (!mesa_read_text_file(path, &text, &len, &io_error)) {
            error_set(err, line, "فائل `%s` پڑھی نہیں جا سکی: %s", path,
                      io_error ? io_error : "IO error");
            free(path);
            free(io_error);
            return false;
        }
        free(path);
        free(io_error);
        *out = value_text_take(text);
        (void)len;
        return true;
    }

    if (strcmp(name, "لکھو") == 0) {
        if (nargs != 2) {
            return error_set(err, line, "لکھو کو ٹھیک 2 دلائل درکار ہیں");
        }
        MesaValue raw_path = value_empty();
        if (!eval_expr(engine, args[0], &raw_path, err)) return false;
        char *path = NULL;
        bool ok = to_text_copy(&raw_path, line, "فائل کا راستہ", &path, err);
        value_free(&raw_path);
        if (!ok) return false;
        MesaValue raw_text = value_empty();
        if (!eval_expr(engine, args[1], &raw_text, err)) {
            free(path);
            return false;
        }
        char *text = NULL;
        if (raw_text.kind == MESA_TEXT) {
            text = xstrdup(raw_text.text ? raw_text.text : "");
        } else {
            text = format_value_dup(&raw_text);
        }
        value_free(&raw_text);
        size_t len = strlen(text);
        char *io_error = NULL;
        if (!mesa_write_file(path, text, len, &io_error)) {
            error_set(err, line, "فائل `%s` لکھی نہیں جا سکی: %s", path,
                      io_error ? io_error : "IO error");
            free(path);
            free(text);
            free(io_error);
            return false;
        }
        free(path);
        free(text);
        free(io_error);
        *out = value_number((double)len);
        return true;
    }

    FunctionDef *def = engine_find_function(engine, name);
    if (!def) {
        return error_set(err, line, "نامعلوم فنکشن `%s`", name);
    }
    return call_user(engine, def, args, nargs, line, out, err);
}

static bool eval_expr(Engine *engine, const Expr *expr, MesaValue *out,
                      MesaError *err) {
    switch (expr->kind) {
        case EX_NUM:
            *out = value_number(expr->as.number);
            return true;
        case EX_TEXT:
            *out = value_text_take(xstrdup(expr->as.text ? expr->as.text : ""));
            return true;
        case EX_BOOL:
            *out = value_bool(expr->as.boolean);
            return true;
        case EX_EMPTY:
            *out = value_empty();
            return true;
        case EX_CELL:
            return eval_ref(engine, expr->as.cell.col, expr->as.cell.row,
                            expr->line, out, err);
        case EX_RANGE:
            return error_set(
                err, expr->line,
                "A1:A5 جیسی رینج صرف رقم/اوسط/کم/زیادہ/گنتی میں درست ہے");
        case EX_UNARY: {
            MesaValue value = value_empty();
            if (!eval_expr(engine, expr->as.unary.rhs, &value, err)) {
                return false;
            }
            double number;
            if (!to_number(&value, expr->line, &number, err)) {
                value_free(&value);
                return false;
            }
            value_free(&value);
            *out = value_number(-number);
            return true;
        }
        case EX_BINARY: {
            MesaValue left = value_empty();
            if (!eval_expr(engine, expr->as.binary.lhs, &left, err)) {
                return false;
            }
            MesaValue right = value_empty();
            if (!eval_expr(engine, expr->as.binary.rhs, &right, err)) {
                value_free(&left);
                return false;
            }
            return eval_binary(engine, expr->as.binary.op, &left, &right,
                               expr->line, out, err);
        }
        case EX_CALL:
            return eval_call(engine, expr->as.call.name, expr->as.call.args,
                             expr->as.call.nargs, expr->line, out, err);
        case EX_VAR: {
            MesaValue *found = NULL;
            for (size_t f = engine->frame_count; f > 0; f--) {
                found = scope_find(&engine->frames[f - 1], expr->as.var.name);
                if (found) break;
            }
            if (!found) {
                found = scope_find(&engine->globals, expr->as.var.name);
            }
            if (!found) {
                return error_set(err, expr->line, "نامعلوم متغیر `%s`",
                                 expr->as.var.name);
            }
            *out = value_copy(found);
            return true;
        }
    }
    return false;
}

static void define_var(Engine *engine, const char *name, MesaValue value) {
    Scope *scope = engine->frame_count
                       ? &engine->frames[engine->frame_count - 1]
                       : &engine->globals;
    scope_put(scope, name, value);
}

static bool set_var(Engine *engine, const char *name, MesaValue value,
                    size_t line, MesaError *err) {
    for (size_t f = engine->frame_count; f > 0; f--) {
        MesaValue *found = scope_find(&engine->frames[f - 1], name);
        if (found) {
            value_free(found);
            *found = value;
            return true;
        }
    }
    MesaValue *found = scope_find(&engine->globals, name);
    if (found) {
        value_free(found);
        *found = value;
        return true;
    }
    value_free(&value);
    return error_set(err, line,
                     "نامعلوم متغیر `%s` (پہلے `رکھو` سے متعین کریں)", name);
}

static bool grid_lines(Engine *engine, char ***out_lines, size_t *out_count,
                       MesaError *err) {
    char **lines = NULL;
    size_t count = 0, cap = 0;
    for (unsigned row = 0; row < 99; row++) {
        for (unsigned col = 0; col < 8; col++) {
            size_t index = (size_t)row * 8u + col;
            if (!engine->cells[index]) continue;
            MesaValue value = value_empty();
            if (!eval_expr(engine, engine->cells[index], &value, err)) {
                for (size_t k = 0; k < count; k++) free(lines[k]);
                free(lines);
                return false;
            }
            char *display = format_value_dup(&value);
            bool empty = value.kind == MESA_EMPTY || display[0] == '\0';
            value_free(&value);
            if (empty) {
                free(display);
                continue;
            }
            char *name = cell_name(col, row);
            MesaString line;
            mesa_string_init(&line);
            mesa_string_appendf(&line, "%s | %s", name, display);
            free(name);
            free(display);
            if (count == cap) {
                cap = cap ? cap * 2 : 32;
                lines = xrealloc(lines, cap * sizeof(*lines));
            }
            lines[count++] = mesa_string_take(&line);
        }
    }
    *out_lines = lines;
    *out_count = count;
    return true;
}

static bool call_user(Engine *engine, FunctionDef *def, Expr **args,
                      size_t nargs, size_t line, MesaValue *out,
                      MesaError *err) {
    if (nargs != def->param_count) {
        return error_set(err, line,
                         "فنکشن `%s` کو %zu دلیل درکار، ملیں %zu", def->name,
                         def->param_count, nargs);
    }
    Scope frame;
    memset(&frame, 0, sizeof(frame));
    for (size_t i = 0; i < nargs; i++) {
        MesaValue arg = value_empty();
        if (!eval_expr(engine, args[i], &arg, err)) {
            scope_clear(&frame);
            return false;
        }
        scope_put(&frame, def->params[i], arg);
    }
    if (engine->frame_count >= MESA_MAX_CALL_DEPTH) {
        scope_clear(&frame);
        return error_set(err, line,
                         "فنکشن کال کی گہرائی %u سے تجاوز کر گئی",
                         MESA_MAX_CALL_DEPTH);
    }
    engine->frames[engine->frame_count] = frame;
    engine->frame_count++;
    Flow flow;
    bool ok = exec_block(engine, def->body, def->body_count, &flow, err);
    engine->frame_count--;
    scope_clear(&engine->frames[engine->frame_count]);
    if (!ok) {
        return false;
    }
    if (flow.returning) {
        *out = flow.value;
    } else {
        *out = value_empty();
    }
    return true;
}

static bool exec_stmt(Engine *engine, const Stmt *stmt, Flow *out,
                      MesaError *err) {
    *out = flow_normal();
    switch (stmt->kind) {
        case ST_ASSIGN:
            return engine_assign(engine, stmt->as.assign.col,
                                 stmt->as.assign.row, stmt->as.assign.expr,
                                 err);
        case ST_SHOW: {
            MesaValue value = value_empty();
            if (!eval_expr(engine, stmt->as.show.expr, &value, err)) {
                return false;
            }
            char *display = format_value_dup(&value);
            value_free(&value);
            const Expr *expr = stmt->as.show.expr;
            if (expr->kind == EX_CELL) {
                char *name = cell_name(expr->as.cell.col, expr->as.cell.row);
                engine_push_show(engine, name, display);
                MesaString line;
                mesa_string_init(&line);
                mesa_string_appendf(&line, "%s = %s", name, display);
                engine_push_out_line(engine, mesa_string_take(&line));
                free(name);
            } else if (expr->kind == EX_VAR) {
                engine_push_show(engine, expr->as.var.name, display);
                MesaString line;
                mesa_string_init(&line);
                mesa_string_appendf(&line, "%s = %s", expr->as.var.name,
                                    display);
                engine_push_out_line(engine, mesa_string_take(&line));
            } else {
                engine_push_out_line(engine, xstrdup(display));
            }
            free(display);
            return true;
        }
        case ST_GRID: {
            char **lines = NULL;
            size_t count = 0;
            if (!grid_lines(engine, &lines, &count, err)) {
                return false;
            }
            for (size_t i = 0; i < count; i++) {
                engine_push_out_line(engine, lines[i]);
            }
            free(lines);
            return true;
        }
        case ST_LET: {
            MesaValue value = value_empty();
            if (!eval_expr(engine, stmt->as.var.expr, &value, err)) {
                return false;
            }
            define_var(engine, stmt->as.var.name, value);
            return true;
        }
        case ST_SET: {
            MesaValue value = value_empty();
            if (!eval_expr(engine, stmt->as.var.expr, &value, err)) {
                return false;
            }
            return set_var(engine, stmt->as.var.name, value, stmt->line, err);
        }
        case ST_IF: {
            MesaValue condition = value_empty();
            if (!eval_expr(engine, stmt->as.ifs.cond, &condition, err)) {
                return false;
            }
            bool truthy = value_truthy(&condition);
            value_free(&condition);
            if (truthy) {
                return exec_block(engine, stmt->as.ifs.then_body,
                                  stmt->as.ifs.then_count, out, err);
            }
            return exec_block(engine, stmt->as.ifs.else_body,
                              stmt->as.ifs.else_count, out, err);
        }
        case ST_WHILE: {
            size_t iterations = 0;
            for (;;) {
                MesaValue condition = value_empty();
                if (!eval_expr(engine, stmt->as.whiles.cond, &condition,
                               err)) {
                    return false;
                }
                bool truthy = value_truthy(&condition);
                value_free(&condition);
                if (!truthy) break;
                iterations++;
                if (iterations > MESA_MAX_LOOP_ITERATIONS) {
                    return error_set(err, stmt->line,
                                     "لوپ کی حد %u سے تجاوز کر گئی",
                                     MESA_MAX_LOOP_ITERATIONS);
                }
                Flow body_flow;
                if (!exec_block(engine, stmt->as.whiles.body,
                                stmt->as.whiles.body_count, &body_flow, err)) {
                    return false;
                }
                if (body_flow.returning) {
                    *out = body_flow;
                    return true;
                }
            }
            return true;
        }
        case ST_FUNCTION:
            if (engine->frame_count == 0) {
                return true;
            }
            return error_set(err, 1,
                             "فنکشن صرف اعلی سطح پر تعریف ہو سکتا ہے");
        case ST_RETURN: {
            if (engine->frame_count == 0) {
                return error_set(err, stmt->line,
                                 "`واپس` صرف فنکشن کے اندر درست ہے");
            }
            MesaValue value = value_empty();
            if (stmt->as.ret.expr) {
                if (!eval_expr(engine, stmt->as.ret.expr, &value, err)) {
                    return false;
                }
            }
            out->returning = true;
            out->value = value;
            return true;
        }
    }
    return false;
}

static bool exec_block(Engine *engine, Stmt **stmts, size_t count, Flow *out,
                       MesaError *err) {
    *out = flow_normal();
    for (size_t i = 0; i < count; i++) {
        Flow flow;
        if (!exec_stmt(engine, stmts[i], &flow, err)) {
            return false;
        }
        if (flow.returning) {
            *out = flow;
            return true;
        }
    }
    return true;
}

/* =========================================================================
 * Snapshot + public execute
 * ====================================================================== */

static void report_append_cell(MesaReport *report, MesaCellView cell) {
    report->cells = xrealloc(report->cells,
                             (report->cell_count + 1) * sizeof(*report->cells));
    report->cells[report->cell_count++] = cell;
}

static void snapshot(Engine *engine, MesaReport *report) {
    for (unsigned row = 0; row < 99; row++) {
        for (unsigned col = 0; col < 8; col++) {
            size_t index = (size_t)row * 8u + col;
            const Expr *expr = engine->cells[index];
            if (!expr) continue;
            MesaCellView cell = {0};
            cell.name = cell_name(col, row);
            cell.source = render_expr_dup(expr);
            cell.formula = !expr_is_literal(expr);
            MesaValue value = value_empty();
            MesaError cell_err = {0};
            if (eval_expr(engine, expr, &value, &cell_err)) {
                cell.display = format_value_dup(&value);
                value_free(&value);
            } else {
                cell.display = xstrdup("#ERR");
            }
            mesa_error_free(&cell_err);
            report_append_cell(report, cell);
        }
    }
}

void mesa_report_free(MesaReport *report) {
    if (!report) return;
    free(report->output);
    report->output = NULL;
    mesa_error_free(&report->error);
    for (size_t i = 0; i < report->cell_count; i++) {
        free(report->cells[i].name);
        free(report->cells[i].source);
        free(report->cells[i].display);
    }
    free(report->cells);
    report->cells = NULL;
    report->cell_count = 0;
    for (size_t i = 0; i < report->show_count; i++) {
        free(report->shows[i].name);
        free(report->shows[i].display);
    }
    free(report->shows);
    report->shows = NULL;
    report->show_count = 0;
}

MesaReport mesa_execute(const char *source) {
    mesa_runtime_init();
    if (!source) source = "";
    MesaReport report;
    memset(&report, 0, sizeof(report));
    Program program;
    if (!parse_program(source, &program, &report.error)) {
        return report;
    }
    Engine *engine = xmalloc(sizeof(*engine));
    memset(engine, 0, sizeof(*engine));
    if (!install_functions(engine, &program, &report.error)) {
        engine_free(engine);
        free(engine);
        program_free(&program);
        return report;
    }
    bool failed = false;
    for (size_t i = 0; i < program.stmt_count; i++) {
        Flow flow;
        if (!exec_stmt(engine, program.stmts[i], &flow, &report.error)) {
            failed = true;
            break;
        }
        if (flow.returning) {
            value_free(&flow.value);
            error_set(&report.error, 1,
                      "`واپس` صرف فنکشن کے اندر درست ہے");
            failed = true;
            break;
        }
    }
    (void)failed;
    snapshot(engine, &report);

    MesaString output;
    mesa_string_init(&output);
    for (size_t i = 0; i < engine->out_count; i++) {
        if (i) mesa_string_append_char(&output, '\n');
        mesa_string_append(&output, engine->out_lines[i]);
    }
    report.output = mesa_string_take(&output);

    report.shows = engine->shows;
    report.show_count = engine->show_count;
    engine->shows = NULL;
    engine->show_count = 0;
    engine->show_cap = 0;

    engine_free(engine);
    free(engine);
    program_free(&program);
    return report;
}

/* =========================================================================
 * Embedded examples and UTF-8 file helpers
 * ====================================================================== */

static char *file_io_message(const char *path, int errnum) {
    MesaString msg;
    mesa_string_init(&msg);
    if (errnum) {
        mesa_string_appendf(&msg, "%s (os error %d)", strerror(errnum), errnum);
    } else {
        mesa_string_append(&msg, "I/O error");
    }
    (void)path;
    return mesa_string_take(&msg);
}

bool mesa_read_text_file(const char *path, char **out_text, size_t *out_len,
                         char **out_error) {
    *out_text = NULL;
    *out_len = 0;
    *out_error = NULL;
    FILE *file = fopen(path, "rb");
    if (!file) {
        *out_error = file_io_message(path, errno);
        return false;
    }
    MesaString data;
    mesa_string_init(&data);
    unsigned char chunk[8192];
    for (;;) {
        size_t n = fread(chunk, 1, sizeof(chunk), file);
        if (n) mesa_string_append_n(&data, (const char *)chunk, n);
        if (n < sizeof(chunk)) {
            if (ferror(file)) {
                int saved = errno;
                fclose(file);
                *out_error = file_io_message(path, saved);
                mesa_string_free(&data);
                return false;
            }
            break;
        }
    }
    fclose(file);
    if (!mesa_utf8_valid(data.data ? data.data : "", data.len)) {
        mesa_string_free(&data);
        *out_error = xstrdup("stream did not contain valid UTF-8");
        return false;
    }
    if (memchr(data.data ? data.data : "", '\0', data.len) != NULL) {
        mesa_string_free(&data);
        *out_error = xstrdup("text file contains NUL");
        return false;
    }
    *out_len = data.len;
    *out_text = mesa_string_take(&data);
    return true;
}

bool mesa_write_file(const char *path, const char *bytes, size_t len,
                     char **out_error) {
    *out_error = NULL;
    FILE *file = fopen(path, "wb");
    if (!file) {
        *out_error = file_io_message(path, errno);
        return false;
    }
    bool ok = true;
    if (len && fwrite(bytes, 1, len, file) != len) {
        ok = false;
    }
    int saved = errno;
    if (fclose(file) != 0 && ok) {
        ok = false;
        saved = errno;
    }
    if (!ok) {
        *out_error = file_io_message(path, saved);
        return false;
    }
    return true;
}
