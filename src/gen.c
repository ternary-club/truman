#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"

#define FRAME_STACK_TRYTES 6561
#define MIN_FRAME_TRYTES 3
#define MAX_ARRAY 4782969
#define MAX_LOOPS 256
#define TRIT_SHIFT 8

typedef struct {
    char *data;
    size_t length, capacity;
} text;

static void put(text *t, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(0, 0, fmt, args);
    va_end(args);
    if (t->length + (size_t)n + 1 > t->capacity) {
        t->capacity = (t->length + (size_t)n + 1) * 2;
        t->data = realloc(t->data, t->capacity);
    }
    va_start(args, fmt);
    vsnprintf(t->data + t->length, t->capacity - t->length, fmt, args);
    va_end(args);
    t->length += (size_t)n;
}

static char *fmt(const char *format, ...) {
    va_list args;
    va_start(args, format);
    int n = vsnprintf(0, 0, format, args);
    va_end(args);
    char *s = tm_arena_alloc((size_t)n + 1);
    va_start(args, format);
    vsnprintf(s, (size_t)n + 1, format, args);
    va_end(args);
    return s;
}

typedef enum { SYM_CONST, SYM_GLOBAL, SYM_LOCAL, SYM_FUNC } sym_kind;

typedef struct {
    sym_kind kind;
    char name[MAX_NAME + 1];
    type type;
    tc_big value;
    const char *terry;
    const decl *func;
} symbol;

typedef struct {
    const char *text;
    int level;
} val;

typedef struct {
    const program *prog;
    const char *src;
    truman_result *result;
    text data, code;
    symbol *globals;
    int global_count;
    symbol *locals;
    int local_count, local_capacity;
    int labels, local_names, strings;
    const decl *fn;
    int frame_used, temp_used, temp_max;
    int ret_label;
    int breaks[MAX_LOOPS], continues[MAX_LOOPS], loop_depth;
    int use_print_str, use_read, use_zero, use_copy, use_print_triple;
    int commented_line;
} gen;

static const char *const BUILTINS[] = {"print", "print_trits", "print_char", "print_str", "read_char", "read_int", "eof",
                                       "open",  "read",        "write",      "close",     "len",       "exit",     0};

static int is_builtin(const char *name) {
    for (int i = 0; BUILTINS[i]; i++)
        if (strcmp(BUILTINS[i], name) == 0) return 1;
    return 0;
}

static void error_at(gen *g, int line, int column, const char *format, ...) {
    char buffer[400];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    tm_diag(g->result, line, column, "%s", buffer);
}

static int eval_width(base_type b) { return b == B_TRIT ? 9 : (int)b; }
static int trytes_of(base_type b) { return b == B_TRIPLE ? 9 : b == B_WORD ? 3 : 1; }

static char *big_text(tc_big v) {
    if (tc_big_fits_i64(v)) return fmt("%lld", (long long)tc_big_to_i64(v));
    char digits[200];
    int n = 0, negative = tc_big_sign(v) < 0;
    if (negative) v = tc_big_neg(v);
    tc_big ten = tc_big_from_i64(10);
    while (!tc_big_is_zero(v)) {
        tc_big q, r;
        tc_big_divmod(v, ten, &q, &r);
        digits[n++] = (char)('0' + tc_big_to_i64(r));
        v = q;
    }
    char *s = tm_arena_alloc((size_t)n + 2);
    int k = 0;
    if (negative) s[k++] = '-';
    while (n) s[k++] = digits[--n];
    s[k] = 0;
    return s;
}

static tc_big wrap_to(tc_big v, base_type b) { return tc_big_wrap(v, b == B_TRIT ? 1 : (int)b); }

static symbol *find_global(gen *g, const char *name) {
    for (int i = 0; i < g->global_count; i++)
        if (strcmp(g->globals[i].name, name) == 0) return &g->globals[i];
    return 0;
}

static symbol *lookup(gen *g, const char *name) {
    for (int i = g->local_count - 1; i >= 0; i--)
        if (strcmp(g->locals[i].name, name) == 0) return &g->locals[i];
    return find_global(g, name);
}

static symbol *add_global(gen *g) {
    g->globals = realloc(g->globals, sizeof *g->globals * (size_t)(g->global_count + 1));
    symbol *s = &g->globals[g->global_count++];
    memset(s, 0, sizeof *s);
    return s;
}

static symbol *add_local(gen *g) {
    if (g->local_count == g->local_capacity)
        g->locals = realloc(g->locals, sizeof *g->locals * (size_t)(g->local_capacity = g->local_capacity * 2 + 16));
    symbol *s = &g->locals[g->local_count++];
    memset(s, 0, sizeof *s);
    return s;
}

static int new_label(gen *g) { return ++g->labels; }

static void put_label(gen *g, int label) { put(&g->code, "T%d\n", label); }

static void line_comment(gen *g, int line) {
    if (line == g->commented_line) return;
    g->commented_line = line;
    const char *p = g->src;
    for (int l = 1; l < line && *p; l++) {
        while (*p && *p != '\n') p++;
        if (*p) p++;
    }
    while (*p == ' ' || *p == '\t') p++;
    const char *end = p;
    while (*end && *end != '\n') end++;
    while (end > p && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r')) end--;
    put(&g->code, "    # %.*s\n", (int)(end - p), p);
}

static void emit(gen *g, const char *format, ...) {
    char buffer[2048];
    va_list args;
    va_start(args, format);
    int n = vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    if (n >= (int)sizeof buffer) {
        char *big = malloc((size_t)n + 1);
        va_start(args, format);
        vsnprintf(big, (size_t)n + 1, format, args);
        va_end(args);
        put(&g->code, "    %s\n", big);
        free(big);
        return;
    }
    put(&g->code, "    %s\n", buffer);
}

static base_type max_base(base_type a, base_type b) { return a > b ? a : b; }

static int is_comparison(const char *op) {
    return !strcmp(op, "<") || !strcmp(op, "<=") || !strcmp(op, ">") || !strcmp(op, ">=") || !strcmp(op, "==") ||
           !strcmp(op, "!=");
}

static int is_logic(const char *op) { return !strcmp(op, "and") || !strcmp(op, "or") || !strcmp(op, "xor"); }

static base_type type_of(gen *g, const expr *e) {
    switch (e->kind) {
        case X_NUM:
            return B_WORD;
        case X_RAW:
            return (base_type)e->raw_width;
        case X_STR:
            return B_NONE;
        case X_NAME: {
            symbol *s = lookup(g, e->name);
            if (!s) return B_WORD;
            if (s->kind == SYM_CONST) return B_WORD;
            if (s->kind == SYM_FUNC || s->type.shape != SHAPE_SCALAR) return B_NONE;
            return s->type.base;
        }
        case X_INDEX: {
            symbol *s = lookup(g, e->name);
            if (!s || s->kind == SYM_CONST || s->kind == SYM_FUNC) return B_WORD;
            return s->type.base;
        }
        case X_CALL: {
            if (!strcmp(e->name, "eof")) return B_TRIT;
            if (!strcmp(e->name, "read_char") || !strcmp(e->name, "read_int") || !strcmp(e->name, "open") ||
                !strcmp(e->name, "read") || !strcmp(e->name, "write") || !strcmp(e->name, "close") || !strcmp(e->name, "len"))
                return B_WORD;
            if (is_builtin(e->name)) return B_NONE;
            symbol *s = find_global(g, e->name);
            return s && s->kind == SYM_FUNC ? s->func->result : B_WORD;
        }
        case X_UNARY:
            return type_of(g, e->a);
        case X_BINARY:
            if (is_comparison(e->op) || !strcmp(e->op, "<=>")) return B_TRIT;
            return max_base(type_of(g, e->a), type_of(g, e->b));
    }
    return B_WORD;
}

static int has_call(gen *g, const expr *e) {
    if (!e) return 0;
    switch (e->kind) {
        case X_CALL:
            if (!strcmp(e->name, "len") || !strcmp(e->name, "eof")) return 0;
            return 1;
        case X_INDEX:
        case X_UNARY:
            return has_call(g, e->a);
        case X_BINARY:
            return has_call(g, e->a) || has_call(g, e->b);
        default:
            return 0;
    }
}

static int array_length(gen *g, const expr *e, int64_t *count) {
    if (e->kind != X_NAME) return 0;
    symbol *s = lookup(g, e->name);
    if (!s || (s->kind != SYM_GLOBAL && s->kind != SYM_LOCAL) || s->type.shape != SHAPE_ARRAY) return 0;
    *count = s->type.count;
    return 1;
}

static int is_const(gen *g, const expr *e) {
    switch (e->kind) {
        case X_NUM:
            return 1;
        case X_NAME: {
            symbol *s = lookup(g, e->name);
            return s && s->kind == SYM_CONST;
        }
        case X_CALL: {
            int64_t n;
            return !strcmp(e->name, "len") && e->arg_count == 1 && array_length(g, e->args[0], &n);
        }
        case X_UNARY:
            return is_const(g, e->a);
        case X_BINARY:
            return is_const(g, e->a) && is_const(g, e->b);
        default:
            return 0;
    }
}

static int report_unknown(gen *g, const expr *e) {
    if (!e) return 0;
    int found = 0;
    if ((e->kind == X_NAME || e->kind == X_INDEX) && !lookup(g, e->name)) {
        error_at(g, e->line, e->column, "unknown name '%s'", e->name);
        found = 1;
    }
    if (e->kind == X_CALL && !is_builtin(e->name) && !lookup(g, e->name)) {
        error_at(g, e->line, e->column, "unknown function '%s'", e->name);
        found = 1;
    }
    found |= report_unknown(g, e->a);
    found |= report_unknown(g, e->b);
    for (int i = 0; i < e->arg_count; i++) found |= report_unknown(g, e->args[i]);
    return found;
}

static tc_big tritwise(const char *op, tc_big x, tc_big y, int n) {
    int8_t dx[81], dy[81], dz[81];
    tc_big_to_digits(x, dx, n);
    tc_big_to_digits(y, dy, n);
    for (int i = 0; i < n; i++) {
        int a = dx[i], b = dy[i], s = a + b;
        if (!strcmp(op, "&")) dz[i] = (int8_t)(a < b ? a : b);
        else if (!strcmp(op, "|")) dz[i] = (int8_t)(a > b ? a : b);
        else if (!strcmp(op, "~&")) dz[i] = (int8_t)-(a < b ? a : b);
        else if (!strcmp(op, "~|")) dz[i] = (int8_t)-(a > b ? a : b);
        else if (!strcmp(op, "^")) dz[i] = (int8_t)-(a * b);
        else if (!strcmp(op, "**")) dz[i] = (int8_t)((s > 0) - (s < 0));
        else if (!strcmp(op, "/%")) dz[i] = (int8_t)(a == b ? a : 0);
        else dz[i] = (int8_t)(s == 2 ? -1 : s == -2 ? 1 : s);
    }
    return tc_big_from_digits(dz, n);
}

static tc_big monadic(const char *op, tc_big x, int n) {
    if (!strcmp(op, "-") || !strcmp(op, "~") || !strcmp(op, "not")) return tc_big_wrap(tc_big_neg(x), n);
    if (!strcmp(op, "+/")) return tc_big_wrap(tc_big_add(x, tc_big_from_i64(1)), n);
    if (!strcmp(op, "-/")) return tc_big_wrap(tc_big_sub(x, tc_big_from_i64(1)), n);
    int8_t d[81];
    tc_big_to_digits(x, d, n);
    for (int i = 0; i < n; i++) {
        int a = d[i];
        if (!strcmp(op, "%|")) d[i] = (int8_t)(a == 1 ? 1 : -1);
        else if (!strcmp(op, "%/")) d[i] = (int8_t)(a == 0 ? 1 : -1);
        else if (!strcmp(op, "%-")) d[i] = (int8_t)(a == -1 ? 1 : -1);
        else if (!strcmp(op, "/\\")) d[i] = (int8_t)(a > 0 ? a : 0);
        else d[i] = (int8_t)(a < 0 ? a : 0);
    }
    return tc_big_from_digits(d, n);
}

static const char *logic_op(const char *op) { return !strcmp(op, "and") ? "&" : !strcmp(op, "or") ? "|" : "^"; }

static int compare_holds(const char *op, int sign) {
    if (!strcmp(op, "<")) return sign < 0;
    if (!strcmp(op, "<=")) return sign <= 0;
    if (!strcmp(op, ">")) return sign > 0;
    if (!strcmp(op, ">=")) return sign >= 0;
    if (!strcmp(op, "==")) return sign == 0;
    return sign != 0;
}

static int fold(gen *g, const expr *e, int width, tc_big *out) {
    switch (e->kind) {
        case X_NUM:
            *out = tc_big_wrap(e->number, width);
            return 1;
        case X_NAME: {
            symbol *s = lookup(g, e->name);
            if (!s || s->kind != SYM_CONST) return 0;
            *out = tc_big_wrap(s->value, width);
            return 1;
        }
        case X_CALL: {
            int64_t n;
            if (strcmp(e->name, "len") || e->arg_count != 1 || !array_length(g, e->args[0], &n)) return 0;
            *out = tc_big_wrap(tc_big_from_i64(n), width);
            return 1;
        }
        case X_UNARY: {
            tc_big x;
            if (!fold(g, e->a, width, &x)) return 0;
            *out = monadic(e->op, x, width);
            return 1;
        }
        case X_BINARY: {
            tc_big x, y;
            if (is_comparison(e->op)) {
                if (!fold(g, e->a, 27, &x) || !fold(g, e->b, 27, &y)) return 0;
                *out = tc_big_from_i64(compare_holds(e->op, tc_big_sign(tc_big_sub(x, y))) ? 1 : -1);
                return 1;
            }
            if (!fold(g, e->a, width, &x) || !fold(g, e->b, width, &y)) return 0;
            const char *op = is_logic(e->op) ? logic_op(e->op) : e->op;
            int logical = op[0] == '=' && op[1];
            if (logical) op++;
            if (!strcmp(op, "<=>")) *out = tc_big_from_i64(tc_big_sign(tc_big_sub(x, y)));
            else if (!strcmp(op, "+")) *out = tc_big_add(x, y);
            else if (!strcmp(op, "-")) *out = tc_big_sub(x, y);
            else if (!strcmp(op, "*")) *out = tc_big_mul(x, y);
            else if (!strcmp(op, "/") || !strcmp(op, "%")) {
                if (tc_big_is_zero(y)) {
                    error_at(g, e->line, e->column, "division by zero in a constant");
                    *out = tc_big_from_i64(0);
                    return 1;
                }
                tc_big q, r;
                tc_big_divmod(x, y, &q, &r);
                *out = !strcmp(op, "/") ? q : r;
            } else
                *out = tritwise(op, x, y, width);
            *out = tc_big_wrap(*out, width);
            if (logical) *out = tc_big_from_i64(tc_big_sign(*out));
            return 1;
        }
        default:
            return 0;
    }
}

static val atom(const char *s) { return (val){s, 1}; }

static val number_val(tc_big v) { return (val){big_text(v), tc_big_sign(v) < 0 ? 2 : 1}; }

static const char *paren(val v, int max_level) { return v.level > max_level ? fmt("(%s)", v.text) : v.text; }

static int op_level(const char *op) {
    if (!strcmp(op, "*") || !strcmp(op, "/") || !strcmp(op, "%")) return 3;
    if (!strcmp(op, "+") || !strcmp(op, "-")) return 4;
    if (!strcmp(op, "<=>")) return 6;
    return 5;
}

static const char *frame_name(gen *g) { return fmt("%s", g->fn->name); }

static const char *temp_ref(gen *g, int offset, int width) {
    const char *base = offset ? fmt("3f + temps_%s + %d", frame_name(g), offset) : fmt("3f + temps_%s", frame_name(g));
    return width == 27 ? fmt("word[%s]", base) : fmt("[%s]", base);
}

static int alloc_temp(gen *g) {
    int offset = g->temp_used;
    g->temp_used += 3;
    if (g->temp_used > g->temp_max) g->temp_max = g->temp_used;
    return offset;
}

static val spill(gen *g, val v, int width) {
    const char *ref = temp_ref(g, alloc_temp(g), width);
    emit(g, "%s = %s", ref, v.text);
    return atom(ref);
}

static const char *local_ref(const symbol *s, base_type b) { return b == B_TRIT || b == B_TRYTE ? fmt("[3f + %s]", s->terry) : fmt("word[3f + %s]", s->terry); }

static val lower(gen *g, const expr *e, int width);
static void lower_triple(gen *g, const expr *e);
static val emit_call(gen *g, const expr *e, int want);

static val zero(void) { return atom("0"); }

static const char *element_ref(const symbol *s, val index) {
    base_type b = s->type.base;
    if (s->kind == SYM_GLOBAL) return fmt("%s[%s]", s->terry, index.text);
    const char *base = s->type.shape == SHAPE_REF ? fmt("word[3f + %s]", s->terry) : fmt("3f + %s", s->terry);
    const char *offset = trytes_of(b) == 1 ? paren(index, 4) : fmt("%s * %d", paren(index, 3), trytes_of(b));
    return trytes_of(b) == 1 ? fmt("[%s + %s]", base, offset) : fmt("word[%s + %s]", base, offset);
}

static symbol *array_symbol(gen *g, const expr *e, int report) {
    symbol *s = lookup(g, e->name);
    if (!s) {
        if (report) error_at(g, e->line, e->column, "unknown name '%s'", e->name);
        return 0;
    }
    if ((s->kind != SYM_GLOBAL && s->kind != SYM_LOCAL) || s->type.shape == SHAPE_SCALAR) {
        if (report) error_at(g, e->line, e->column, "'%s' is not an array", e->name);
        return 0;
    }
    return s;
}

static symbol *scalar_symbol(gen *g, const expr *e) {
    symbol *s = lookup(g, e->name);
    if (!s) {
        error_at(g, e->line, e->column, "unknown name '%s'", e->name);
        return 0;
    }
    if (s->kind == SYM_FUNC) {
        error_at(g, e->line, e->column, "'%s' is a function", e->name);
        return 0;
    }
    if (s->kind != SYM_CONST && s->type.shape != SHAPE_SCALAR) {
        error_at(g, e->line, e->column, "'%s' is an array; index it", e->name);
        return 0;
    }
    return s;
}

static int triple_allowed(const expr *e) {
    if (e->kind == X_UNARY) return !strcmp(e->op, "-");
    if (e->kind == X_BINARY)
        return !strcmp(e->op, "+") || !strcmp(e->op, "-") || !strcmp(e->op, "*") || !strcmp(e->op, "<=>") || is_comparison(e->op);
    return 1;
}

static int check_triple_ops(gen *g, const expr *e) {
    if ((e->kind == X_UNARY || e->kind == X_BINARY) && !triple_allowed(e) &&
        (type_of(g, e->a) == B_TRIPLE || (e->kind == X_BINARY && type_of(g, e->b) == B_TRIPLE))) {
        error_at(g, e->line, e->column, "a triple supports only +, -, *, comparisons and print");
        return 0;
    }
    return 1;
}

static const char *triple_sign(gen *g, const expr *a, const expr *b) {
    lower_triple(g, a);
    if (b) {
        emit(g, "push 9a");
        lower_triple(g, b);
        emit(g, "MOV 9c, 9a");
        emit(g, "pop 9a");
        emit(g, "CMP 9a, 9c");
    } else {
        emit(g, "CMPI 9a, 0");
    }
    const char *ref = temp_ref(g, alloc_temp(g), 27);
    int minus = new_label(g), zero_label = new_label(g), plus = new_label(g), end = new_label(g);
    emit(g, "BR3 T%d, T%d, T%d", minus, zero_label, plus);
    put_label(g, minus);
    emit(g, "%s = -1", ref);
    emit(g, "goto T%d", end);
    put_label(g, zero_label);
    emit(g, "%s = 0", ref);
    emit(g, "goto T%d", end);
    put_label(g, plus);
    emit(g, "%s = 1", ref);
    put_label(g, end);
    return ref;
}

static void lower_pair(gen *g, const expr *a, const expr *b, int width, val *x, val *y) {
    *x = lower(g, a, width);
    if (has_call(g, b) && !is_const(g, a)) *x = spill(g, *x, width);
    *y = lower(g, b, width);
}

static val lower(gen *g, const expr *e, int width) {
    if (!check_triple_ops(g, e)) return zero();
    if (e->kind != X_RAW && e->kind != X_STR && is_const(g, e)) {
        tc_big v;
        fold(g, e, width, &v);
        return number_val(v);
    }
    switch (e->kind) {
        case X_RAW:
            return atom(e->raw);
        case X_NUM:
            return number_val(tc_big_wrap(e->number, width));
        case X_STR:
            error_at(g, e->line, e->column, "a string can only initialize or be passed as a tryte array");
            return zero();
        case X_NAME: {
            symbol *s = scalar_symbol(g, e);
            if (!s) return zero();
            return atom(s->kind == SYM_GLOBAL ? s->terry : local_ref(s, s->type.base));
        }
        case X_INDEX: {
            symbol *s = array_symbol(g, e, 1);
            if (!s) return zero();
            val index = lower(g, e->a, 27);
            return atom(element_ref(s, index));
        }
        case X_CALL: {
            if (!strcmp(e->name, "eof")) {
                if (e->arg_count) error_at(g, e->line, e->column, "eof takes no arguments");
                return atom("truman_eof");
            }
            if (!strcmp(e->name, "len")) {
                if (e->arg_count != 1) error_at(g, e->line, e->column, "len takes 1 argument");
                else if (e->args[0]->kind == X_NAME && array_symbol(g, e->args[0], 0))
                    error_at(g, e->args[0]->line, e->args[0]->column, "the length of an array parameter is not known");
                else
                    error_at(g, e->line, e->column, "len needs an array variable");
                return zero();
            }
            return emit_call(g, e, 1);
        }
        case X_UNARY: {
            val x = lower(g, e->a, width);
            const char *op = !strcmp(e->op, "not") ? "-" : e->op;
            return (val){fmt("%s%s", op, x.level > 1 ? fmt("(%s)", x.text) : x.text), 2};
        }
        case X_BINARY: {
            if (is_comparison(e->op) || !strcmp(e->op, "<=>")) {
                const char *cond;
                if (type_of(g, e->a) == B_TRIPLE || type_of(g, e->b) == B_TRIPLE) {
                    if (!check_triple_ops(g, e->a) || !check_triple_ops(g, e->b)) return zero();
                    cond = triple_sign(g, e->a, e->b);
                } else {
                    val x, y;
                    lower_pair(g, e->a, e->b, !strcmp(e->op, "<=>") ? width : 27, &x, &y);
                    cond = fmt("%s <=> %s", paren(x, 5), paren(y, 5));
                    if (!strcmp(e->op, "<=>")) return (val){cond, 6};
                }
                if (!strcmp(e->op, "<=>")) return atom(cond);
                return (val){fmt("%s ? %s 1 : -1", cond, e->op), 7};
            }
            val x, y;
            lower_pair(g, e->a, e->b, width, &x, &y);
            const char *op = is_logic(e->op) ? logic_op(e->op) : e->op;
            int level = op_level(op);
            return (val){fmt("%s %s %s", paren(x, level), op, paren(y, level - 1)), level};
        }
    }
    return zero();
}

static void load_triple_constant(gen *g, tc_big v) {
    if (tc_big_in_range(v, 27)) {
        emit(g, "9a = %s", big_text(v));
        return;
    }
    tc_big lo = tc_big_wrap(v, 27), rest, mid, hi;
    tc_big_divmod(tc_big_sub(v, lo), tc_big_pow3(27), &rest, 0);
    mid = tc_big_wrap(rest, 27);
    tc_big_divmod(tc_big_sub(rest, mid), tc_big_pow3(27), &hi, 0);
    emit(g, "9a = %s", big_text(hi));
    emit(g, "SHL 9a, 27");
    emit(g, "9c = %s", big_text(mid));
    emit(g, "ADD 9a, 9c");
    emit(g, "SHL 9a, 27");
    emit(g, "9c = %s", big_text(lo));
    emit(g, "ADD 9a, 9c");
}

static void lower_triple(gen *g, const expr *e) {
    if (!check_triple_ops(g, e)) return;
    if (e->kind != X_RAW && e->kind != X_STR && is_const(g, e)) {
        tc_big v;
        fold(g, e, 81, &v);
        load_triple_constant(g, v);
        return;
    }
    if (e->kind == X_NAME) {
        symbol *s = lookup(g, e->name);
        if (s && (s->kind == SYM_GLOBAL || s->kind == SYM_LOCAL) && s->type.shape == SHAPE_SCALAR &&
            s->type.base == B_TRIPLE) {
            if (s->kind == SYM_GLOBAL) emit(g, "9a = %s", s->terry);
            else emit(g, "LD 9a, [3f + %s]", s->terry);
            return;
        }
    }
    if (e->kind == X_UNARY && !strcmp(e->op, "-")) {
        lower_triple(g, e->a);
        emit(g, "NEG 9a");
        return;
    }
    if (e->kind == X_BINARY && (!strcmp(e->op, "+") || !strcmp(e->op, "-") || !strcmp(e->op, "*"))) {
        lower_triple(g, e->a);
        emit(g, "push 9a");
        lower_triple(g, e->b);
        emit(g, "MOV 9c, 9a");
        emit(g, "pop 9a");
        emit(g, "%s 9a, 9c", !strcmp(e->op, "+") ? "ADD" : !strcmp(e->op, "-") ? "SUB" : "MUL");
        return;
    }
    val v = lower(g, e, 27);
    emit(g, "3a = %s", v.text);
    emit(g, "9a = 3a");
}

static int printable(const int *chars, int n) {
    for (int i = 0; i < n; i++)
        if (!((chars[i] >= 32 && chars[i] < 127) || chars[i] == '\n' || chars[i] == '\t')) return 0;
    return 1;
}

static void put_string(text *out, const int *chars, int n) {
    put(out, "\"");
    for (int i = 0; i < n; i++) {
        int c = chars[i];
        if (c == '\n') put(out, "\\n");
        else if (c == '\t') put(out, "\\t");
        else if (c == '"' || c == '\\') put(out, "\\%c", c);
        else put(out, "%c", c);
    }
    put(out, "\"");
}

static const char *array_address(gen *g, const expr *e, base_type element, const char *what) {
    if (e->kind == X_STR) {
        if (element != B_TRYTE) {
            error_at(g, e->line, e->column, "a string is a tryte array; %s needs a %s array", what,
                     element == B_TRIT ? "trit" : "word");
            return "0";
        }
        int n = ++g->strings;
        put(&g->data, "tryte s%d[%d] = ", n, e->char_count ? e->char_count : 1);
        if (e->char_count && printable(e->chars, e->char_count)) {
            put_string(&g->data, e->chars, e->char_count);
        } else {
            put(&g->data, "{");
            for (int i = 0; i < e->char_count; i++)
                put(&g->data, "%s%s", i ? ", " : "", big_text(tc_big_wrap(tc_big_from_i64(e->chars[i]), 9)));
            if (!e->char_count) put(&g->data, "0");
            put(&g->data, "}");
        }
        put(&g->data, "\n");
        return fmt("@s%d", n);
    }
    if (e->kind != X_NAME) {
        error_at(g, e->line, e->column, "%s needs an array variable", what);
        return "0";
    }
    symbol *s = array_symbol(g, e, 1);
    if (!s) return "0";
    if (s->type.base != element) {
        error_at(g, e->line, e->column, "%s needs a %s array", what,
                 element == B_TRIT ? "trit" : element == B_TRYTE ? "tryte" : "word");
        return "0";
    }
    if (s->kind == SYM_GLOBAL) return fmt("@%s", s->terry);
    return s->type.shape == SHAPE_REF ? fmt("word[3f + %s]", s->terry) : fmt("3f + %s", s->terry);
}

static const char *ROWS = "abcd";

static void load_register(gen *g, int index, base_type base, val v) {
    if (base == B_TRIT || base == B_TRYTE) {
        emit(g, "1%c = %s", ROWS[index], v.text);
        emit(g, "3%c = 1%c", ROWS[index], ROWS[index]);
    } else {
        emit(g, "3%c = %s", ROWS[index], v.text);
    }
}

typedef struct {
    int is_array;
    base_type base;
    const char *what;
} arg_spec;

static int lower_args(gen *g, const expr *call, const arg_spec *specs, int count, const char **texts, base_type *bases) {
    for (int i = 0; i < count; i++) {
        const expr *a = call->args[i];
        bases[i] = specs[i].base;
        if (specs[i].is_array) {
            texts[i] = array_address(g, a, specs[i].base, specs[i].what);
            continue;
        }
        if (a->kind == X_STR) {
            error_at(g, a->line, a->column, "a string can only initialize or be passed as a tryte array");
            texts[i] = "0";
            continue;
        }
        if (type_of(g, a) == B_NONE && a->kind == X_CALL) {
            error_at(g, a->line, a->column, "'%s' does not return a value", a->name);
            texts[i] = "0";
            continue;
        }
        val v = lower(g, a, eval_width(specs[i].base));
        int later_call = 0;
        for (int j = i + 1; j < count; j++)
            if (!specs[j].is_array && has_call(g, call->args[j])) later_call = 1;
        if (later_call && !is_const(g, a)) v = spill(g, v, eval_width(specs[i].base));
        texts[i] = v.text;
    }
    return 1;
}

static int arity(gen *g, const expr *e, int low, int high) {
    if (e->arg_count < low || e->arg_count > high) {
        if (low == high) error_at(g, e->line, e->column, "%s takes %d argument%s", e->name, low, low == 1 ? "" : "s");
        else error_at(g, e->line, e->column, "%s takes %d or %d arguments", e->name, low, high);
        return 0;
    }
    return 1;
}

static val result_value(gen *g, int want) {
    if (!want) return zero();
    const char *ref = temp_ref(g, alloc_temp(g), 27);
    emit(g, "%s = 3a", ref);
    return atom(ref);
}

static void void_check(gen *g, const expr *e, int want) {
    if (want) error_at(g, e->line, e->column, "'%s' does not return a value", e->name);
}

static val emit_builtin(gen *g, const expr *e, int want) {
    const char *t[4];
    base_type b[4];
    const char *n = e->name;
    if (!strcmp(n, "print") || !strcmp(n, "print_trits") || !strcmp(n, "print_char") || !strcmp(n, "exit")) {
        void_check(g, e, want);
        if (!arity(g, e, 1, 1)) return zero();
        if (!strcmp(n, "print") && type_of(g, e->args[0]) == B_TRIPLE) {
            lower_triple(g, e->args[0]);
            g->use_print_triple = 1;
            emit(g, "gosub TrumanPrintTriple");
            return zero();
        }
        if (type_of(g, e->args[0]) == B_TRIPLE) {
            error_at(g, e->args[0]->line, e->args[0]->column, "a triple supports only +, -, *, comparisons and print");
            return zero();
        }
        arg_spec spec[1] = {{0, B_WORD, n}};
        lower_args(g, e, spec, 1, t, b);
        emit(g, "3a = %s", t[0]);
        if (!strcmp(n, "print")) {
            emit(g, "3b = 0");
            emit(g, "call 1");
        } else if (!strcmp(n, "print_trits")) {
            emit(g, "3b = 1");
            emit(g, "call 1");
        } else {
            emit(g, "call %d", !strcmp(n, "exit") ? 0 : 2);
        }
        return zero();
    }
    if (!strcmp(n, "print_str")) {
        void_check(g, e, want);
        if (!arity(g, e, 1, 2)) return zero();
        arg_spec spec[2] = {{1, B_TRYTE, "print_str"}, {0, B_WORD, "print_str"}};
        lower_args(g, e, spec, e->arg_count, t, b);
        if (e->arg_count == 1) {
            const expr *a = e->args[0];
            int64_t count = 0;
            if (a->kind == X_STR) count = a->char_count;
            else if (a->kind == X_NAME && !array_length(g, a, &count)) {
                symbol *s = lookup(g, a->name);
                if (s && (s->kind == SYM_GLOBAL || s->kind == SYM_LOCAL) && s->type.shape == SHAPE_REF)
                    error_at(g, a->line, a->column, "the length of an array parameter is not known; pass it");
            }
            t[1] = fmt("%lld", (long long)count);
        }
        emit(g, "3a = %s", t[0]);
        emit(g, "3b = %s", t[1]);
        g->use_print_str = 1;
        emit(g, "gosub TrumanPrintStr");
        return zero();
    }
    if (!strcmp(n, "read_char") || !strcmp(n, "read_int")) {
        if (!arity(g, e, 0, 0)) return zero();
        g->use_read = 1;
        emit(g, "gosub %s", !strcmp(n, "read_char") ? "TrumanReadChar" : "TrumanReadInt");
        return result_value(g, want);
    }
    if (!strcmp(n, "open")) {
        if (!arity(g, e, 3, 3)) return zero();
        arg_spec spec[3] = {{1, B_TRYTE, "open"}, {0, B_WORD, "open"}, {0, B_WORD, "open"}};
        lower_args(g, e, spec, 3, t, b);
        emit(g, "3a = %s", t[0]);
        emit(g, "3b = %s", t[1]);
        emit(g, "3c = %s", t[2]);
        emit(g, "call 5");
        emit(g, "3a += 3b");
        return result_value(g, want);
    }
    if (!strcmp(n, "read") || !strcmp(n, "write")) {
        if (!arity(g, e, 3, 3)) return zero();
        arg_spec spec[3] = {{0, B_WORD, n}, {1, B_TRYTE, n}, {0, B_WORD, n}};
        lower_args(g, e, spec, 3, t, b);
        emit(g, "3a = %s", t[0]);
        emit(g, "3b = %s", t[1]);
        emit(g, "3c = %s", t[2]);
        emit(g, "call %d", !strcmp(n, "read") ? 6 : 7);
        emit(g, "3a += 3b");
        return result_value(g, want);
    }
    if (!strcmp(n, "close")) {
        if (!arity(g, e, 1, 1)) return zero();
        arg_spec spec[1] = {{0, B_WORD, n}};
        lower_args(g, e, spec, 1, t, b);
        emit(g, "3a = %s", t[0]);
        emit(g, "call 8");
        emit(g, "3a += 3b");
        return result_value(g, want);
    }
    if (!strcmp(n, "eof") || !strcmp(n, "len")) {
        if (!want) {
            error_at(g, e->line, e->column, "the result of %s is not used", n);
            return zero();
        }
        return lower(g, e, 27);
    }
    return zero();
}

static const char *function_label(const char *name) {
    char *s = fmt("F%s", name);
    for (char *p = s + 1; *p; p++)
        if (*p == '_') *p = 'U';
    return s;
}

static val emit_call(gen *g, const expr *e, int want) {
    if (is_builtin(e->name)) return emit_builtin(g, e, want);
    symbol *s = lookup(g, e->name);
    if (!s) {
        error_at(g, e->line, e->column, "unknown function '%s'", e->name);
        return zero();
    }
    if (s->kind != SYM_FUNC) {
        error_at(g, e->line, e->column, "'%s' is not a function", e->name);
        return zero();
    }
    const decl *f = s->func;
    if (e->arg_count != f->param_count) {
        error_at(g, e->line, e->column, "%s takes %d argument%s", e->name, f->param_count, f->param_count == 1 ? "" : "s");
        return zero();
    }
    if (want && !f->result) {
        error_at(g, e->line, e->column, "'%s' does not return a value", e->name);
        return zero();
    }
    arg_spec spec[MAX_PARAMS];
    const char *t[MAX_PARAMS];
    base_type b[MAX_PARAMS];
    for (int i = 0; i < f->param_count; i++) {
        spec[i].is_array = f->params[i].type.shape == SHAPE_REF;
        spec[i].base = f->params[i].type.base;
        spec[i].what = e->name;
    }
    lower_args(g, e, spec, f->param_count, t, b);
    for (int i = 0; i < f->param_count; i++) load_register(g, i, spec[i].is_array ? B_WORD : b[i], atom(t[i]));
    emit(g, "gosub %s", function_label(f->name));
    return result_value(g, want);
}

static void emit_block(gen *g, const block *b);

static void begin_statement(gen *g, int line) {
    g->temp_used = 0;
    line_comment(g, line);
}

static expr *raw_expr(const expr *at, const char *text, int width) {
    expr *e = tm_arena_alloc(sizeof *e);
    e->kind = X_RAW;
    e->line = at->line;
    e->column = at->column;
    e->raw = text;
    e->raw_width = width;
    return e;
}

static void store_value(gen *g, const char *target, base_type base, const expr *value) {
    if (base == B_TRIPLE) {
        lower_triple(g, value);
        emit(g, "ST 9a, [%s]", target);
        return;
    }
    if (value->kind == X_CALL && type_of(g, value) == B_NONE && is_builtin(value->name)) {
        emit_call(g, value, 1);
        return;
    }
    val v = lower(g, value, eval_width(base));
    if (base == B_TRIT) {
        emit(g, "1a = %s", v.text);
        emit(g, "SHL 1a, %d", TRIT_SHIFT);
        emit(g, "SHR 1a, %d", TRIT_SHIFT);
        emit(g, "%s = 1a", target);
    } else {
        emit(g, "%s = %s", target, v.text);
    }
}

static const char *triple_target(const symbol *s) { return s->kind == SYM_GLOBAL ? fmt("@%s", s->terry) : fmt("3f + %s", s->terry); }

static void emit_assign(gen *g, const stmt *st) {
    const expr *t = st->target;
    symbol *s = lookup(g, t->name);
    if (!s) {
        error_at(g, t->line, t->column, "unknown name '%s'", t->name);
        return;
    }
    if (s->kind == SYM_CONST) {
        error_at(g, t->line, t->column, "a constant cannot be assigned to");
        return;
    }
    if (s->kind == SYM_FUNC) {
        error_at(g, t->line, t->column, "'%s' is a function", t->name);
        return;
    }
    const expr *value = st->value;
    const char *target;
    const expr *target_expr = t;
    if (t->kind == X_INDEX) {
        if (s->type.shape == SHAPE_SCALAR) {
            error_at(g, t->line, t->column, "'%s' is not an array", t->name);
            return;
        }
        val index = lower(g, t->a, 27);
        if ((has_call(g, value) || (strcmp(st->op, "=") && has_call(g, t->a))) && !is_const(g, t->a))
            index = spill(g, index, 27);
        target = element_ref(s, index);
        target_expr = raw_expr(t, target, s->type.base);
    } else {
        if (s->type.shape != SHAPE_SCALAR) {
            error_at(g, t->line, t->column, "an array cannot be assigned; assign its elements");
            return;
        }
        target = s->type.base == B_TRIPLE ? triple_target(s) : s->kind == SYM_GLOBAL ? s->terry : local_ref(s, s->type.base);
        if (s->type.base != B_TRIPLE) target_expr = raw_expr(t, target, s->type.base);
    }
    if (strcmp(st->op, "=")) {
        expr *b = tm_arena_alloc(sizeof *b);
        b->kind = X_BINARY;
        b->line = st->line;
        b->column = st->column;
        snprintf(b->op, sizeof b->op, "%.*s", (int)strlen(st->op) - 1, st->op);
        b->a = (expr *)target_expr;
        b->b = (expr *)value;
        value = b;
    }
    if (value->kind == X_STR) {
        error_at(g, value->line, value->column, "a string can only initialize or be passed as a tryte array");
        return;
    }
    store_value(g, target, s->type.base, value);
}

static int64_t array_count(gen *g, const type *t, int line, int column) {
    tc_big n;
    if (!t->count_expr || !is_const(g, t->count_expr)) {
        if (!report_unknown(g, t->count_expr))
            error_at(g, t->count_expr ? t->count_expr->line : line, t->count_expr ? t->count_expr->column : column,
                 "an array length must be a constant");
        return 0;
    }
    fold(g, t->count_expr, 27, &n);
    if (tc_big_sign(n) <= 0 || tc_big_to_i64(n) > MAX_ARRAY) {
        error_at(g, t->count_expr->line, t->count_expr->column, "an array length must be between 1 and %d", MAX_ARRAY);
        return 0;
    }
    return tc_big_to_i64(n);
}

static int check_array_type(gen *g, const var_decl *v, type *t) {
    *t = v->type;
    if (t->shape != SHAPE_ARRAY) return 1;
    if (t->base == B_TRIPLE) {
        error_at(g, v->line, v->column, "an array cannot hold triples");
        return 0;
    }
    t->count = array_count(g, t, v->line, v->column);
    return t->count > 0;
}

static int initializer_values(gen *g, const var_decl *v, const type *t, text *out) {
    if (v->init && v->init->kind == X_STR) {
        if (t->base != B_TRYTE) {
            error_at(g, v->init->line, v->init->column, "a string initializes a tryte array");
            return -1;
        }
        if (v->init->char_count > t->count) {
            error_at(g, v->init->line, v->init->column, "more initial values than elements");
            return -1;
        }
        if (v->init->char_count && printable(v->init->chars, v->init->char_count)) {
            put_string(out, v->init->chars, v->init->char_count);
            return v->init->char_count;
        }
        put(out, "{");
        for (int i = 0; i < v->init->char_count; i++)
            put(out, "%s%s", i ? ", " : "", big_text(tc_big_wrap(tc_big_from_i64(v->init->chars[i]), 9)));
        put(out, "}");
        return v->init->char_count;
    }
    if (!v->has_list) {
        error_at(g, v->init->line, v->init->column, "an array is initialized with {...} or a string");
        return -1;
    }
    if (v->init_count > t->count) {
        error_at(g, v->init_list[t->count]->line, v->init_list[t->count]->column, "more initial values than elements");
        return -1;
    }
    put(out, "{");
    for (int i = 0; i < v->init_count; i++) {
        tc_big x;
        if (!is_const(g, v->init_list[i])) {
            if (!report_unknown(g, v->init_list[i]))
                error_at(g, v->init_list[i]->line, v->init_list[i]->column, "an array initializer must be a constant");
            return -1;
        }
        fold(g, v->init_list[i], eval_width(t->base), &x);
        put(out, "%s%s", i ? ", " : "", big_text(wrap_to(x, t->base)));
    }
    put(out, "}");
    return v->init_count;
}

static const char *data_size(base_type b) { return b == B_TRIPLE ? "triple" : b == B_WORD ? "word" : "tryte"; }

static int declared_here(gen *g, const char *name, int line, int column, int scope_start) {
    for (int i = scope_start; i < g->local_count; i++)
        if (!strcmp(g->locals[i].name, name)) {
            error_at(g, line, column, "'%s' is already declared", name);
            return 1;
        }
    return 0;
}

static void emit_local_var(gen *g, const stmt *st) {
    const var_decl *v = &st->var;
    type t;
    if (!check_array_type(g, v, &t)) return;
    int size = t.shape == SHAPE_ARRAY ? (int)(t.count * trytes_of(t.base)) : trytes_of(t.base);
    const char *name = fmt("l%d_%s", ++g->local_names, v->name);
    put(&g->data, "const %s = %d\n", name, g->frame_used);
    g->frame_used += size;
    symbol tmp;
    memset(&tmp, 0, sizeof tmp);
    tmp.kind = SYM_LOCAL;
    strcpy(tmp.name, v->name);
    tmp.type = t;
    tmp.terry = name;
    if (t.shape == SHAPE_ARRAY) {
        emit(g, "3a = 3f + %s", name);
        emit(g, "3b = %d", size);
        emit(g, "gosub TrumanZero");
        g->use_zero = 1;
        if (v->init || v->has_list) {
            text values = {0};
            int n = initializer_values(g, v, &t, &values);
            if (n > 0) {
                int id = ++g->strings;
                put(&g->data, "%s s%d[%d] = %s\n", data_size(t.base), id, n, values.data);
                emit(g, "3a = 3f + %s", name);
                emit(g, "3b = @s%d", id);
                emit(g, "3c = %d", n * trytes_of(t.base));
                emit(g, "gosub TrumanCopy");
                g->use_copy = 1;
            }
            free(values.data);
        }
    } else {
        if (v->has_list) {
            error_at(g, v->line, v->column, "only an array takes {...}");
        } else if (v->init && v->init->kind == X_STR) {
            error_at(g, v->init->line, v->init->column, "a string initializes a tryte array");
        } else {
            expr zero_expr;
            memset(&zero_expr, 0, sizeof zero_expr);
            zero_expr.kind = X_NUM;
            zero_expr.number = tc_big_from_i64(0);
            store_value(g, t.base == B_TRIPLE ? fmt("3f + %s", name) : local_ref(&tmp, t.base), t.base,
                        v->init ? v->init : &zero_expr);
        }
    }
    if (!declared_here(g, v->name, v->line, v->column, 0)) *add_local(g) = tmp;
}

static void emit_branch(gen *g, const expr *cond, int then_label, int else_label) {
    if (!check_triple_ops(g, cond)) return;
    if (type_of(g, cond) == B_TRIPLE) {
        emit(g, "goto %s ? > T%d : T%d", triple_sign(g, cond, 0), then_label, else_label);
        return;
    }
    if (cond->kind == X_BINARY && is_comparison(cond->op) && type_of(g, cond->a) != B_TRIPLE &&
        type_of(g, cond->b) != B_TRIPLE && !is_const(g, cond)) {
        val x, y;
        lower_pair(g, cond->a, cond->b, 27, &x, &y);
        emit(g, "goto %s <=> %s ? %s T%d : T%d", paren(x, 5), paren(y, 5), cond->op, then_label, else_label);
        return;
    }
    val v = lower(g, cond, 27);
    emit(g, "goto %s ? > T%d : T%d", paren(v, 6), then_label, else_label);
}

static void push_scope(gen *g, int *saved) { *saved = g->local_count; }
static void pop_scope(gen *g, int saved) { g->local_count = saved; }

static void emit_scoped_block(gen *g, const block *b) {
    int saved;
    push_scope(g, &saved);
    emit_block(g, b);
    pop_scope(g, saved);
}

static void emit_if(gen *g, const stmt *st) {
    int end = new_label(g);
    for (int i = 0; i < st->cond_count; i++) {
        if (i) begin_statement(g, st->branch_lines[i]);
        int then_label = new_label(g), next = new_label(g);
        g->temp_used = 0;
        emit_branch(g, st->conds[i], then_label, next);
        put_label(g, then_label);
        emit_scoped_block(g, &st->blocks[i]);
        emit(g, "goto T%d", end);
        put_label(g, next);
    }
    if (st->has_else) {
        line_comment(g, st->else_line);
        emit_scoped_block(g, &st->else_block);
    }
    put_label(g, end);
}

static void emit_when(gen *g, const stmt *st) {
    const char *cond;
    if (!check_triple_ops(g, st->value)) return;
    if (type_of(g, st->value) == B_TRIPLE) cond = triple_sign(g, st->value, 0);
    else cond = paren(lower(g, st->value, 27), 6);
    int end = new_label(g), labels[3];
    for (int i = 0; i < 3; i++) labels[i] = st->arm_present[i] ? new_label(g) : end;
    emit(g, "goto %s ? < T%d == T%d > T%d", cond, labels[0], labels[1], labels[2]);
    int remaining = st->arm_present[0] + st->arm_present[1] + st->arm_present[2];
    for (int i = 0; i < 3; i++) {
        if (!st->arm_present[i]) continue;
        put_label(g, labels[i]);
        line_comment(g, st->arm_lines[i]);
        emit_scoped_block(g, &st->arms[i]);
        if (--remaining) emit(g, "goto T%d", end);
    }
    put_label(g, end);
}

static void loop_body(gen *g, const block *b, int brk, int cont) {
    if (g->loop_depth == MAX_LOOPS) {
        error_at(g, 1, 1, "loops are nested too deeply");
        return;
    }
    g->breaks[g->loop_depth] = brk;
    g->continues[g->loop_depth] = cont;
    g->loop_depth++;
    emit_scoped_block(g, b);
    g->loop_depth--;
}

static void emit_while(gen *g, const stmt *st) {
    int top = new_label(g), body = new_label(g), end = new_label(g);
    put_label(g, top);
    emit_branch(g, st->value, body, end);
    put_label(g, body);
    loop_body(g, &st->blocks[0], end, top);
    emit(g, "goto T%d", top);
    put_label(g, end);
}

static void emit_for(gen *g, const stmt *st) {
    const expr *t = st->target;
    symbol *s = lookup(g, t->name);
    if (!s || (s->kind != SYM_GLOBAL && s->kind != SYM_LOCAL) || s->type.shape != SHAPE_SCALAR || s->type.base != B_WORD) {
        error_at(g, t->line, t->column, "the loop variable must be a word variable");
        return;
    }
    tc_big step = tc_big_from_i64(1);
    if (st->step) {
        if (!is_const(g, st->step)) {
            if (!report_unknown(g, st->step))
                error_at(g, st->step->line, st->step->column, "the step must be a nonzero constant");
            return;
        }
        fold(g, st->step, 27, &step);
        if (tc_big_is_zero(step)) {
            error_at(g, st->step->line, st->step->column, "the step must be a nonzero constant");
            return;
        }
    }
    const char *var = s->kind == SYM_GLOBAL ? s->terry : local_ref(s, B_WORD);
    const char *bound_name = fmt("l%d_bound", ++g->local_names);
    put(&g->data, "const %s = %d\n", bound_name, g->frame_used);
    g->frame_used += 3;
    const char *bound = fmt("word[3f + %s]", bound_name);
    store_value(g, var, B_WORD, st->from);
    g->temp_used = 0;
    store_value(g, bound, B_WORD, st->to);
    int top = new_label(g), body = new_label(g), next = new_label(g), end = new_label(g);
    put_label(g, top);
    emit(g, "goto %s <=> %s ? %s T%d : T%d", var, bound, tc_big_sign(step) > 0 ? ">" : "<", end, body);
    put_label(g, body);
    loop_body(g, &st->blocks[0], end, next);
    put_label(g, next);
    emit(g, "%s += %s", var, big_text(step));
    emit(g, "goto T%d", top);
    put_label(g, end);
}

static void emit_return(gen *g, const stmt *st) {
    base_type r = g->fn->result;
    if (st->value && !r) {
        error_at(g, st->value->line, st->value->column, "%s returns no value", g->fn->name);
        return;
    }
    if (!st->value && r) {
        error_at(g, st->line, st->column, "return needs a value");
        return;
    }
    if (st->value) {
        if (st->value->kind == X_STR) {
            error_at(g, st->value->line, st->value->column, "a string can only initialize or be passed as a tryte array");
            return;
        }
        if (r == B_WORD) {
            store_value(g, "3a", B_WORD, st->value);
        } else {
            store_value(g, "1a", r, st->value);
            emit(g, "3a = 1a");
        }
    }
    emit(g, "goto T%d", g->ret_label);
}

static void emit_stmt(gen *g, const stmt *st) {
    begin_statement(g, st->line);
    switch (st->kind) {
        case S_VAR:
            emit_local_var(g, st);
            break;
        case S_ASSIGN:
            emit_assign(g, st);
            break;
        case S_CALL:
            emit_call(g, st->value, 0);
            break;
        case S_RETURN:
            emit_return(g, st);
            break;
        case S_IF:
            emit_if(g, st);
            break;
        case S_WHEN:
            emit_when(g, st);
            break;
        case S_WHILE:
            emit_while(g, st);
            break;
        case S_FOR:
            emit_for(g, st);
            break;
        case S_BREAK:
        case S_CONTINUE:
            if (!g->loop_depth) {
                error_at(g, st->line, st->column, "%s outside a loop", st->kind == S_BREAK ? "break" : "continue");
                break;
            }
            emit(g, "goto T%d", st->kind == S_BREAK ? g->breaks[g->loop_depth - 1] : g->continues[g->loop_depth - 1]);
            break;
    }
}

static void emit_block(gen *g, const block *b) {
    for (int i = 0; i < b->count; i++) emit_stmt(g, b->items[i]);
}

static void emit_function(gen *g, const decl *f) {
    g->fn = f;
    g->frame_used = 0;
    g->temp_max = 0;
    g->local_count = 0;
    g->loop_depth = 0;
    g->ret_label = new_label(g);
    const char *name = f->name;
    put(&g->code, "\n");
    line_comment(g, f->line);
    put(&g->code, "%s\n", function_label(name));
    emit(g, "push 3f");
    emit(g, "3f = truman_top");
    emit(g, "truman_top = 3f + frame_%s", name);
    emit(g, "goto truman_top <=> truman_limit ? > TrumanOverflow : Continue");
    for (int i = 0; i < f->param_count; i++) {
        const param *p = &f->params[i];
        const char *slot = fmt("l%d_%s", ++g->local_names, p->name);
        put(&g->data, "const %s = %d\n", slot, g->frame_used);
        symbol tmp;
        memset(&tmp, 0, sizeof tmp);
        tmp.kind = SYM_LOCAL;
        strcpy(tmp.name, p->name);
        tmp.type = p->type;
        tmp.terry = slot;
        if (p->type.shape == SHAPE_REF) {
            g->frame_used += 3;
            emit(g, "word[3f + %s] = 3%c", slot, ROWS[i]);
        } else {
            g->frame_used += trytes_of(p->type.base);
            if (p->type.base == B_TRIT) {
                emit(g, "SHL 1%c, %d", ROWS[i], TRIT_SHIFT);
                emit(g, "SHR 1%c, %d", ROWS[i], TRIT_SHIFT);
            }
            emit(g, "%s = %s%c", local_ref(&tmp, p->type.base), p->type.base == B_WORD ? "3" : "1", ROWS[i]);
        }
        if (!declared_here(g, p->name, p->line, p->column, 0)) *add_local(g) = tmp;
    }
    emit_block(g, &f->body);
    if (f->result) emit(g, "3a = 0");
    put_label(g, g->ret_label);
    emit(g, "truman_top = 3f");
    emit(g, "pop 3f");
    emit(g, "return");
    int frame = g->frame_used + g->temp_max;
    if (frame < MIN_FRAME_TRYTES) frame = MIN_FRAME_TRYTES;
    put(&g->data, "const temps_%s = %d\n", name, g->frame_used);
    put(&g->data, "const frame_%s = %d\n", name, frame);
}

static void emit_global_var(gen *g, const decl *d) {
    const var_decl *v = &d->var;
    type t;
    if (!check_array_type(g, v, &t)) return;
    const char *name = fmt("v_%s", v->name);
    if (t.shape == SHAPE_ARRAY) {
        put(&g->data, "%s %s[%lld]", data_size(t.base), name, (long long)t.count);
        if (v->init || v->has_list) {
            text values = {0};
            int n = initializer_values(g, v, &t, &values);
            if (n > 0) put(&g->data, " = %s", values.data);
            free(values.data);
        }
        put(&g->data, "\n");
    } else {
        tc_big value = tc_big_from_i64(0);
        if (v->has_list) {
            error_at(g, v->line, v->column, "only an array takes {...}");
        } else if (v->init && v->init->kind == X_STR) {
            error_at(g, v->init->line, v->init->column, "a string initializes a tryte array");
        } else if (v->init) {
            if (!is_const(g, v->init)) {
                if (!report_unknown(g, v->init))
                    error_at(g, v->init->line, v->init->column, "a global initializer must be a constant");
            }
            else fold(g, v->init, eval_width(t.base), &value);
        }
        put(&g->data, "%s %s = %s\n", data_size(t.base), name, big_text(wrap_to(value, t.base)));
    }
    symbol *s = add_global(g);
    s->kind = SYM_GLOBAL;
    strcpy(s->name, v->name);
    s->type = t;
    s->terry = name;
}

static void register_function(gen *g, const decl *d) {
    for (int i = 0; i < d->param_count; i++) {
        const param *p = &d->params[i];
        if (p->type.shape == SHAPE_ARRAY)
            error_at(g, p->line, p->column, "an array parameter is written %s[]", data_size(p->type.base));
        else if (p->type.base == B_TRIPLE)
            error_at(g, p->line, p->column, "a triple cannot be a parameter");
        for (int j = 0; j < i; j++)
            if (!strcmp(d->params[j].name, p->name)) error_at(g, p->line, p->column, "'%s' is already declared", p->name);
    }
    if (d->result == B_TRIPLE) error_at(g, d->line, d->column, "a function cannot return a triple");
    if (!strcmp(d->name, "main") && (d->param_count || d->result))
        error_at(g, d->line, d->column, "main takes no parameters and returns no value");
    symbol *s = add_global(g);
    s->kind = SYM_FUNC;
    strcpy(s->name, d->name);
    s->func = d;
}

static void emit_runtime(gen *g) {
    text *c = &g->code;
    put(c, "\nTrumanOverflow\n    3a = 98\n    call 0\n");
    if (g->use_print_str)
        put(c,
            "\nTrumanPrintStr\n    3c = 3a\n    3d = 3a + 3b\nTrumanPrintStrLoop\n"
            "    goto 3c <=> 3d ? < TrumanPrintStrNext : TrumanPrintStrDone\nTrumanPrintStrNext\n    3a = [3c]\n"
            "    call 2\n    3c += 1\n    goto TrumanPrintStrLoop\nTrumanPrintStrDone\n    return\n");
    if (g->use_read)
        put(c,
            "\nTrumanReadChar\n    call 3\n    goto 3b <=> -1 ? == TrumanSetEof : Continue\n    return\n"
            "TrumanReadInt\n    call 4\n    goto 3b <=> -1 ? == TrumanSetEof : Continue\n    return\n"
            "TrumanSetEof\n    truman_eof = 1\n    return\n");
    if (g->use_zero)
        put(c,
            "\nTrumanZero\n    3b = 3a + 3b\nTrumanZeroLoop\n    goto 3a <=> 3b ? < TrumanZeroNext : TrumanZeroDone\n"
            "TrumanZeroNext\n    [3a] = 0\n    3a += 1\n    goto TrumanZeroLoop\nTrumanZeroDone\n    return\n");
    if (g->use_copy)
        put(c,
            "\nTrumanCopy\n    3c = 3a + 3c\nTrumanCopyLoop\n    goto 3a <=> 3c ? < TrumanCopyNext : TrumanCopyDone\n"
            "TrumanCopyNext\n    [3a] = [3b]\n    3a += 1\n    3b += 1\n    goto TrumanCopyLoop\nTrumanCopyDone\n    return\n");
    if (g->use_print_triple)
        put(c,
            "\nTrumanPrintTriple\n    CMPI 9a, 0\n    BRT >=, TrumanPrintTripleDigits\n    push 9a\n    3a = 45\n"
            "    call 2\n    pop 9a\n    NEG 9a\nTrumanPrintTripleDigits\n    3d = -1\n    push 3d\n    3d = 10\n"
            "TrumanPrintTripleLoop\n    MOV 9c, 9a\n    MOD 9c, 3d\n    push 3g\n    DIV 9a, 3d\n    CMPI 9a, 0\n"
            "    BRT !=, TrumanPrintTripleLoop\nTrumanPrintTripleOut\n    pop 3a\n    CMPI 3a, 0\n"
            "    BRT <, TrumanPrintTripleDone\n    3a += 48\n    call 2\n    goto TrumanPrintTripleOut\n"
            "TrumanPrintTripleDone\n    return\n");
}

char *tm_generate(const program *prog, const char *src, truman_result *result) {
    gen g;
    memset(&g, 0, sizeof g);
    g.prog = prog;
    g.src = src;
    g.result = result;
    put(&g.data, "const truman_limit = @truman_frames + %d\n", FRAME_STACK_TRYTES);
    put(&g.data, "word truman_top = @truman_frames\n");
    put(&g.data, "tryte truman_eof = -1\n");
    char *accepted = calloc((size_t)prog->count + 1, 1);
    for (int i = 0; i < prog->count; i++) {
        const decl *d = prog->items[i];
        accepted[i] = 1;
        if (is_builtin(d->name)) {
            error_at(&g, d->line, d->column, "'%s' is a built-in function", d->name);
            accepted[i] = 0;
            continue;
        }
        for (int j = 0; j < i; j++)
            if (accepted[j] && !strcmp(prog->items[j]->name, d->name)) {
                error_at(&g, d->line, d->column, "'%s' is already declared", d->name);
                accepted[i] = 0;
                break;
            }
    }
    for (int i = 0; i < prog->count; i++)
        if (accepted[i] && prog->items[i]->kind == D_FUNC) register_function(&g, prog->items[i]);
    const decl *main_fn = 0;
    for (int i = 0; i < prog->count; i++) {
        const decl *d = prog->items[i];
        if (d->kind == D_FUNC && !strcmp(d->name, "main")) main_fn = d;
        if (!accepted[i]) continue;
        if (d->kind == D_CONST) {
            tc_big value = tc_big_from_i64(0);
            if (d->value->kind == X_STR || !is_const(&g, d->value)) {
                if (!report_unknown(&g, d->value))
                    error_at(&g, d->value->line, d->value->column, "a constant needs a constant expression");
            }
            else
                fold(&g, d->value, 27, &value);
            symbol *s = add_global(&g);
            s->kind = SYM_CONST;
            strcpy(s->name, d->name);
            s->value = value;
        } else if (d->kind == D_VAR) {
            emit_global_var(&g, d);
        }
    }
    if (!main_fn) error_at(&g, 1, 1, "a program needs func main()");
    put(&g.code, "\nStart\n    gosub Fmain\n    goto End\n");
    for (int i = 0; i < prog->count; i++) {
        const decl *d = prog->items[i];
        symbol *s = d->kind == D_FUNC ? find_global(&g, d->name) : 0;
        if (s && s->kind == SYM_FUNC && s->func == d) emit_function(&g, d);
    }
    emit_runtime(&g);
    free(accepted);
    put(&g.data, "tryte truman_frames[%d]\n", FRAME_STACK_TRYTES);
    text out = {0};
    put(&out, "%s%s", g.data.data, g.code.data);
    free(g.data.data);
    free(g.code.data);
    free(g.globals);
    free(g.locals);
    return out.data;
}
