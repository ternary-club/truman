#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"

#define LITERAL_LIMIT_TRITS 162

static const char HEPT[] = "0123456789ABCDEFGHKMNPRTVXZ";

static const char *const OPS[] = {
    "<=>", "=~&", "=~|", "=**", "=/%", "=/+", "~&=", "~|=", "**=", "/%=", "/+=", "=&", "=|", "=^",
    "~&",  "~|",  "**",  "/%",  "/+",  "+/",  "-/",  "%|",  "%/",  "%-",  "/\\", "\\/", "<=", ">=", "==", "!=",
    "+=",  "-=",  "*=",  "/=",  "%=",  "&=",  "|=",  "^=",  "+",   "-",   "*",   "/",   "%",  "&",  "|",  "^",
    "~",   "<",   ">",   "=",   ":",   0};

static const char *const KEYWORDS[] = {"const", "var",   "func",    "end",   "return", "if",      "then",  "elif",
                                       "else",  "while", "do",      "for",   "to",     "step",    "when",  "is",
                                       "less",  "equal", "greater", "break", "continue", "and",   "or",    "not",
                                       "xor",   "true",  "false",   "unknown", "trit", "tryte",   "word",  "triple",
                                       0};

typedef struct arena_block {
    struct arena_block *next;
    max_align_t align;
} arena_block;

static arena_block *arena_head;

void *tm_arena_alloc(size_t size) {
    arena_block *b = calloc(1, sizeof *b + size);
    b->next = arena_head;
    arena_head = b;
    return b + 1;
}

void tm_arena_free_all(void) {
    while (arena_head) {
        arena_block *next = arena_head->next;
        free(arena_head);
        arena_head = next;
    }
}

char *tm_arena_strdup(const char *s) {
    char *d = tm_arena_alloc(strlen(s) + 1);
    strcpy(d, s);
    return d;
}

void tm_diag(truman_result *result, int line, int column, const char *fmt, ...) {
    char buffer[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buffer, sizeof buffer, fmt, args);
    va_end(args);
    for (size_t i = 0; i < result->diagnostic_count; i++)
        if (result->diagnostics[i].line == line && result->diagnostics[i].column == column &&
            strcmp(result->diagnostics[i].message, buffer) == 0)
            return;
    result->diagnostics = realloc(result->diagnostics, (result->diagnostic_count + 1) * sizeof *result->diagnostics);
    truman_diagnostic *d = &result->diagnostics[result->diagnostic_count++];
    d->line = line;
    d->column = column;
    d->message = malloc(strlen(buffer) + 1);
    strcpy(d->message, buffer);
}

void tm_lexer_init(lexer *lx, const char *src, size_t length, truman_result *result) {
    lx->src = src;
    lx->length = length;
    lx->pos = 0;
    lx->line = 1;
    lx->column = 1;
    lx->result = result;
}

static int peek(lexer *lx, size_t ahead) { return lx->pos + ahead < lx->length ? (unsigned char)lx->src[lx->pos + ahead] : 0; }

static void advance(lexer *lx, size_t n) {
    for (size_t i = 0; i < n && lx->pos < lx->length; i++) {
        if (lx->src[lx->pos] == '\n') {
            lx->line++;
            lx->column = 1;
        } else if (((unsigned char)lx->src[lx->pos] & 0xc0) != 0x80) {
            lx->column++;
        }
        lx->pos++;
    }
}

static int ident_char(int c) { return isalnum(c) || c == '_'; }

static int read_char_value(lexer *lx, int *out) {
    int c = peek(lx, 0);
    if (c != '\\') {
        int extra = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
        int value = extra == 3 ? c & 7 : extra == 2 ? c & 15 : extra == 1 ? c & 31 : c;
        advance(lx, 1);
        for (int i = 0; i < extra; i++) {
            value = (value << 6) | (peek(lx, 0) & 0x3f);
            advance(lx, 1);
        }
        *out = value;
        return 1;
    }
    int e = peek(lx, 1);
    advance(lx, 2);
    switch (e) {
        case 'n': *out = '\n'; return 1;
        case 't': *out = '\t'; return 1;
        case '\\': *out = '\\'; return 1;
        case '\'': *out = '\''; return 1;
        case '"': *out = '"'; return 1;
        default: return 0;
    }
}

static int digit_value(int base, int c) {
    if (base == 10 || base == 3) return isdigit(c) && c - '0' < base ? c - '0' : -1;
    if (base == -3) return c == 'N' ? -1 : c == '0' ? 0 : c == '1' ? 1 : -2;
    const char *p = strchr(HEPT, toupper(c));
    return c && p ? (int)(p - HEPT) : -1;
}

static token number(lexer *lx, token t) {
    int base = 10;
    if (peek(lx, 0) == '0' && (peek(lx, 1) == 't' || peek(lx, 1) == 'b' || peek(lx, 1) == 'h')) {
        base = peek(lx, 1) == 't' ? 3 : peek(lx, 1) == 'b' ? -3 : 27;
        advance(lx, 2);
    }
    int radix = base == -3 ? 3 : base;
    tc_big value = tc_big_from_i64(0);
    int count = 0, bad = 0, large = 0;
    while (ident_char(peek(lx, 0))) {
        int d = digit_value(base, peek(lx, 0));
        if ((base == -3 && d == -2) || (base != -3 && d < 0))
            bad = 1;
        else if (!large) {
            value = tc_big_add(tc_big_mul(value, tc_big_from_i64(radix)), tc_big_from_i64(d));
            if (!tc_big_in_range(value, LITERAL_LIMIT_TRITS)) large = 1;
        }
        count++;
        advance(lx, 1);
    }
    if (bad || count == 0) {
        tm_diag(lx->result, t.line, t.column, "invalid digit in number literal");
        t.kind = K_BAD;
        return t;
    }
    if (large) {
        tm_diag(lx->result, t.line, t.column, "number literal is too large");
        t.kind = K_BAD;
        return t;
    }
    t.kind = K_NUMBER;
    t.number = value;
    return t;
}

static int is_keyword(const char *w) {
    for (int i = 0; KEYWORDS[i]; i++)
        if (strcmp(KEYWORDS[i], w) == 0) return 1;
    return 0;
}

token tm_lexer_next(lexer *lx) {
    for (;;) {
        int c = peek(lx, 0);
        if (c == ' ' || c == '\t' || c == '\r')
            advance(lx, 1);
        else if (c == '#')
            while (peek(lx, 0) && peek(lx, 0) != '\n') advance(lx, 1);
        else
            break;
    }
    token t;
    memset(&t, 0, sizeof t);
    t.line = lx->line;
    t.column = lx->column;
    int c = peek(lx, 0);
    if (!c && lx->pos >= lx->length) {
        t.kind = K_EOF;
        return t;
    }
    if (c == '\n') {
        advance(lx, 1);
        t.kind = K_NEWLINE;
        return t;
    }
    if (isdigit(c)) return number(lx, t);
    if (isalpha(c) || c == '_') {
        size_t n = 0;
        int upper = 0;
        while (ident_char(peek(lx, 0))) {
            if (isupper(peek(lx, 0))) upper = 1;
            if (n < MAX_NAME + 1) t.text[n++] = (char)peek(lx, 0);
            advance(lx, 1);
        }
        t.text[n] = 0;
        if (upper) {
            tm_diag(lx->result, t.line, t.column, "names are lowercase");
            t.kind = K_BAD;
            return t;
        }
        if (n > MAX_NAME) {
            tm_diag(lx->result, t.line, t.column, "a name may have at most %d characters", MAX_NAME);
            t.kind = K_BAD;
            return t;
        }
        t.kind = is_keyword(t.text) ? K_KEYWORD : K_NAME;
        return t;
    }
    if (c == '\'') {
        advance(lx, 1);
        int value;
        if (!read_char_value(lx, &value) || peek(lx, 0) != '\'') {
            tm_diag(lx->result, t.line, t.column, "invalid character literal");
            while (peek(lx, 0) && peek(lx, 0) != '\n' && peek(lx, 0) != '\'') advance(lx, 1);
            advance(lx, peek(lx, 0) == '\'');
            t.kind = K_BAD;
            return t;
        }
        advance(lx, 1);
        t.kind = K_NUMBER;
        t.number = tc_big_from_i64(value);
        return t;
    }
    if (c == '"') {
        advance(lx, 1);
        int capacity = 16, bad = 0;
        int *chars = malloc(sizeof(int) * (size_t)capacity);
        while (peek(lx, 0) && peek(lx, 0) != '"' && peek(lx, 0) != '\n') {
            int value, line = lx->line, column = lx->column;
            if (!read_char_value(lx, &value)) {
                tm_diag(lx->result, line, column, "invalid escape in string");
                bad = 1;
            }
            if (t.char_count == capacity) chars = realloc(chars, sizeof(int) * (size_t)(capacity *= 2));
            chars[t.char_count++] = value;
        }
        if (peek(lx, 0) != '"') {
            tm_diag(lx->result, t.line, t.column, "unterminated string");
            free(chars);
            t.kind = K_BAD;
            return t;
        }
        advance(lx, 1);
        t.chars = tm_arena_alloc(sizeof(int) * (size_t)(t.char_count + 1));
        memcpy(t.chars, chars, sizeof(int) * (size_t)t.char_count);
        free(chars);
        t.kind = bad ? K_BAD : K_STRING;
        return t;
    }
    if (strchr("[](){},", c)) {
        t.kind = K_PUNCT;
        t.text[0] = (char)c;
        advance(lx, 1);
        return t;
    }
    for (int i = 0; OPS[i]; i++) {
        size_t n = strlen(OPS[i]);
        if (lx->pos + n <= lx->length && strncmp(lx->src + lx->pos, OPS[i], n) == 0) {
            t.kind = K_OP;
            strcpy(t.text, OPS[i]);
            advance(lx, n);
            return t;
        }
    }
    if (c >= 0x80) {
        int value;
        read_char_value(lx, &value);
        tm_diag(lx->result, t.line, t.column, "unexpected character");
    } else {
        tm_diag(lx->result, t.line, t.column, "unexpected character '%c'", c);
        advance(lx, 1);
    }
    t.kind = K_BAD;
    return t;
}
