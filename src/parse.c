#include <stdlib.h>
#include <string.h>

#include "internal.h"

typedef struct {
    token *toks;
    int count, pos;
    truman_result *result;
    int failed;
} parser;

static token *cur(parser *p) { return &p->toks[p->pos]; }
static token *ahead(parser *p, int n) { return &p->toks[p->pos + n < p->count ? p->pos + n : p->count - 1]; }
static void next(parser *p) {
    if (p->pos < p->count - 1) p->pos++;
}

static int is_kw(parser *p, const char *w) { return cur(p)->kind == K_KEYWORD && strcmp(cur(p)->text, w) == 0; }
static int is_op(parser *p, const char *op) { return cur(p)->kind == K_OP && strcmp(cur(p)->text, op) == 0; }
static int is_punct(parser *p, char c) { return cur(p)->kind == K_PUNCT && cur(p)->text[0] == c; }
static int at_line_end(parser *p) { return cur(p)->kind == K_NEWLINE || cur(p)->kind == K_EOF; }

static void error(parser *p, const char *message) {
    if (!p->failed && cur(p)->kind != K_BAD) tm_diag(p->result, cur(p)->line, cur(p)->column, "%s", message);
    p->failed = 1;
}

static int expect_kw(parser *p, const char *w, const char *message) {
    if (!is_kw(p, w)) {
        error(p, message);
        return 0;
    }
    next(p);
    return 1;
}

static int expect_punct(parser *p, char c, const char *message) {
    if (!is_punct(p, c)) {
        error(p, message);
        return 0;
    }
    next(p);
    return 1;
}

static int expect_op(parser *p, const char *op, const char *message) {
    if (!is_op(p, op)) {
        error(p, message);
        return 0;
    }
    next(p);
    return 1;
}

static void skip_line(parser *p) {
    while (!at_line_end(p)) next(p);
}

static expr *new_expr(token *t, expr_kind kind) {
    expr *e = tm_arena_alloc(sizeof *e);
    e->kind = kind;
    e->line = t->line;
    e->column = t->column;
    return e;
}

static expr *parse_expr(parser *p);

static expr *parse_args(parser *p, expr *call) {
    next(p);
    int capacity = 4;
    call->args = tm_arena_alloc(sizeof(expr *) * (size_t)capacity);
    if (is_punct(p, ')')) {
        next(p);
        return call;
    }
    for (;;) {
        expr *a = parse_expr(p);
        if (!a) return 0;
        if (call->arg_count == capacity) {
            expr **bigger = tm_arena_alloc(sizeof(expr *) * (size_t)(capacity *= 2));
            memcpy(bigger, call->args, sizeof(expr *) * (size_t)call->arg_count);
            call->args = bigger;
        }
        call->args[call->arg_count++] = a;
        if (is_punct(p, ',')) {
            next(p);
            continue;
        }
        if (!expect_punct(p, ')', "expected ',' or ')'")) return 0;
        return call;
    }
}

static expr *parse_primary(parser *p) {
    token *t = cur(p);
    if (t->kind == K_NUMBER) {
        expr *e = new_expr(t, X_NUM);
        e->number = t->number;
        next(p);
        return e;
    }
    if (t->kind == K_STRING) {
        expr *e = new_expr(t, X_STR);
        e->chars = t->chars;
        e->char_count = t->char_count;
        next(p);
        return e;
    }
    if (t->kind == K_KEYWORD && (!strcmp(t->text, "true") || !strcmp(t->text, "false") || !strcmp(t->text, "unknown"))) {
        expr *e = new_expr(t, X_NUM);
        e->number = tc_big_from_i64(!strcmp(t->text, "true") ? 1 : !strcmp(t->text, "false") ? -1 : 0);
        next(p);
        return e;
    }
    if (t->kind == K_NAME) {
        token *n = ahead(p, 1);
        if (n->kind == K_PUNCT && n->text[0] == '(') {
            expr *e = new_expr(t, X_CALL);
            strcpy(e->name, t->text);
            next(p);
            return parse_args(p, e);
        }
        if (n->kind == K_PUNCT && n->text[0] == '[') {
            expr *e = new_expr(t, X_INDEX);
            strcpy(e->name, t->text);
            next(p);
            next(p);
            e->a = parse_expr(p);
            if (!e->a || !expect_punct(p, ']', "expected ']'")) return 0;
            return e;
        }
        expr *e = new_expr(t, X_NAME);
        strcpy(e->name, t->text);
        next(p);
        return e;
    }
    if (is_punct(p, '(')) {
        next(p);
        expr *e = parse_expr(p);
        if (!e || !expect_punct(p, ')', "expected ')'")) return 0;
        return e;
    }
    error(p, "expected an expression");
    return 0;
}

static const char *const UNARY[] = {"-", "~", "+/", "-/", "%|", "%/", "%-", "/\\", "\\/", 0};
static const char *const MUL[] = {"*", "/", "%", 0};
static const char *const ADD[] = {"+", "-", 0};
static const char *const TRIT[] = {"&",  "|",  "^",  "~&",  "~|",  "**",  "/%",  "/+",
                                   "=&", "=|", "=^", "=~&", "=~|", "=**", "=/%", "=/+", 0};
static const char *const CMP[] = {"<", "<=", ">", ">=", "==", "!=", 0};

static int op_in(parser *p, const char *const *ops) {
    if (cur(p)->kind != K_OP) return 0;
    for (int i = 0; ops[i]; i++)
        if (strcmp(ops[i], cur(p)->text) == 0) return 1;
    return 0;
}

static expr *parse_unary(parser *p) {
    if (op_in(p, UNARY)) {
        expr *e = new_expr(cur(p), X_UNARY);
        strcpy(e->op, cur(p)->text);
        next(p);
        e->a = parse_unary(p);
        return e->a ? e : 0;
    }
    return parse_primary(p);
}

static expr *binary(token *t, expr *a, expr *b) {
    expr *e = new_expr(t, X_BINARY);
    strcpy(e->op, t->text);
    e->a = a;
    e->b = b;
    return e;
}

static expr *parse_level(parser *p, int level);

static expr *parse_left_assoc(parser *p, int level, const char *const *ops) {
    expr *e = parse_level(p, level - 1);
    while (e && op_in(p, ops)) {
        token *t = cur(p);
        next(p);
        expr *b = parse_level(p, level - 1);
        if (!b) return 0;
        e = binary(t, e, b);
    }
    return e;
}

static expr *parse_level(parser *p, int level) {
    switch (level) {
        case 2: return parse_unary(p);
        case 3: return parse_left_assoc(p, 3, MUL);
        case 4: return parse_left_assoc(p, 4, ADD);
        case 5: return parse_left_assoc(p, 5, TRIT);
        case 6: {
            expr *e = parse_level(p, 5);
            if (e && is_op(p, "<=>")) {
                token *t = cur(p);
                next(p);
                expr *b = parse_level(p, 5);
                if (!b) return 0;
                e = binary(t, e, b);
            }
            return e;
        }
        case 7: {
            expr *e = parse_level(p, 6);
            if (e && op_in(p, CMP)) {
                token *t = cur(p);
                next(p);
                expr *b = parse_level(p, 6);
                if (!b) return 0;
                e = binary(t, e, b);
                if (op_in(p, CMP)) {
                    error(p, "comparisons do not chain");
                    return 0;
                }
            }
            return e;
        }
        case 8:
            if (is_kw(p, "not")) {
                expr *e = new_expr(cur(p), X_UNARY);
                strcpy(e->op, "not");
                next(p);
                e->a = parse_level(p, 8);
                return e->a ? e : 0;
            }
            return parse_level(p, 7);
        case 9: {
            expr *e = parse_level(p, 8);
            while (e && is_kw(p, "and")) {
                token *t = cur(p);
                next(p);
                expr *b = parse_level(p, 8);
                if (!b) return 0;
                e = binary(t, e, b);
            }
            return e;
        }
        default: {
            expr *e = parse_level(p, 9);
            while (e && (is_kw(p, "or") || is_kw(p, "xor"))) {
                token *t = cur(p);
                next(p);
                expr *b = parse_level(p, 9);
                if (!b) return 0;
                e = binary(t, e, b);
            }
            return e;
        }
    }
}

static expr *parse_expr(parser *p) { return parse_level(p, 10); }

static base_type parse_base(parser *p) {
    static const struct {
        const char *name;
        base_type base;
    } bases[] = {{"trit", B_TRIT}, {"tryte", B_TRYTE}, {"word", B_WORD}, {"triple", B_TRIPLE}};
    for (size_t i = 0; i < sizeof bases / sizeof *bases; i++)
        if (is_kw(p, bases[i].name)) {
            next(p);
            return bases[i].base;
        }
    error(p, "expected a type");
    return B_NONE;
}

static int parse_type(parser *p, type *t, int allow_ref) {
    memset(t, 0, sizeof *t);
    t->base = parse_base(p);
    if (!t->base) return 0;
    if (!is_punct(p, '[')) return 1;
    next(p);
    if (is_punct(p, ']')) {
        if (!allow_ref) {
            error(p, "an array needs a length");
            return 0;
        }
        next(p);
        t->shape = SHAPE_REF;
        return 1;
    }
    t->shape = SHAPE_ARRAY;
    t->count_expr = parse_expr(p);
    return t->count_expr && expect_punct(p, ']', "expected ']'");
}

static int parse_name(parser *p, char *out, int *line, int *column) {
    if (cur(p)->kind != K_NAME) {
        error(p, "expected a name");
        return 0;
    }
    strcpy(out, cur(p)->text);
    *line = cur(p)->line;
    *column = cur(p)->column;
    next(p);
    return 1;
}

static int parse_var(parser *p, var_decl *v) {
    next(p);
    if (!parse_name(p, v->name, &v->line, &v->column)) return 0;
    if (!expect_op(p, ":", "expected ':' and a type")) return 0;
    if (!parse_type(p, &v->type, 0)) return 0;
    if (!is_op(p, "=")) return 1;
    next(p);
    if (is_punct(p, '{')) {
        next(p);
        v->has_list = 1;
        int capacity = 8;
        v->init_list = tm_arena_alloc(sizeof(expr *) * (size_t)capacity);
        for (;;) {
            expr *e = parse_expr(p);
            if (!e) return 0;
            if (v->init_count == capacity) {
                expr **bigger = tm_arena_alloc(sizeof(expr *) * (size_t)(capacity *= 2));
                memcpy(bigger, v->init_list, sizeof(expr *) * (size_t)v->init_count);
                v->init_list = bigger;
            }
            v->init_list[v->init_count++] = e;
            if (is_punct(p, ',')) {
                next(p);
                continue;
            }
            return expect_punct(p, '}', "expected ',' or '}'");
        }
    }
    v->init = parse_expr(p);
    return v->init != 0;
}

static int is_terminator(parser *p) {
    static const char *const words[] = {"end", "elif", "else", "less", "equal", "greater", "true", "false", "unknown", 0};
    if (cur(p)->kind == K_EOF) return 1;
    if (cur(p)->kind != K_KEYWORD) return 0;
    for (int i = 0; words[i]; i++)
        if (strcmp(words[i], cur(p)->text) == 0) {
            if (i >= 3) return ahead(p, 1)->kind == K_OP && strcmp(ahead(p, 1)->text, ":") == 0;
            return 1;
        }
    return 0;
}

static stmt *parse_stmt(parser *p);

static void parse_block(parser *p, block *b) {
    int capacity = 8;
    b->items = tm_arena_alloc(sizeof(stmt *) * (size_t)capacity);
    b->count = 0;
    for (;;) {
        while (cur(p)->kind == K_NEWLINE) next(p);
        if (is_terminator(p)) return;
        p->failed = 0;
        stmt *s = parse_stmt(p);
        if (s && !at_line_end(p) && !is_terminator(p)) error(p, "expected the end of the line");
        if (p->failed || !s) {
            skip_line(p);
            continue;
        }
        if (b->count == capacity) {
            stmt **bigger = tm_arena_alloc(sizeof(stmt *) * (size_t)(capacity *= 2));
            memcpy(bigger, b->items, sizeof(stmt *) * (size_t)b->count);
            b->items = bigger;
        }
        b->items[b->count++] = s;
    }
}

static int close_block(parser *p, int *end_line) {
    *end_line = cur(p)->line;
    p->failed = 0;
    if (!expect_kw(p, "end", "expected 'end'")) return 0;
    return 1;
}

static stmt *new_stmt(parser *p, stmt_kind kind) {
    stmt *s = tm_arena_alloc(sizeof *s);
    s->kind = kind;
    s->line = cur(p)->line;
    s->column = cur(p)->column;
    return s;
}

static stmt *parse_if(parser *p) {
    stmt *s = new_stmt(p, S_IF);
    int capacity = 4, bad = 0;
    s->conds = tm_arena_alloc(sizeof(expr *) * (size_t)capacity);
    s->blocks = tm_arena_alloc(sizeof(block) * (size_t)capacity);
    s->branch_lines = tm_arena_alloc(sizeof(int) * (size_t)capacity);
    for (;;) {
        if (s->cond_count == capacity) {
            capacity *= 2;
            expr **c = tm_arena_alloc(sizeof(expr *) * (size_t)capacity);
            block *b = tm_arena_alloc(sizeof(block) * (size_t)capacity);
            int *l = tm_arena_alloc(sizeof(int) * (size_t)capacity);
            memcpy(c, s->conds, sizeof(expr *) * (size_t)s->cond_count);
            memcpy(b, s->blocks, sizeof(block) * (size_t)s->cond_count);
            memcpy(l, s->branch_lines, sizeof(int) * (size_t)s->cond_count);
            s->conds = c;
            s->blocks = b;
            s->branch_lines = l;
        }
        s->branch_lines[s->cond_count] = cur(p)->line;
        next(p);
        expr *c = parse_expr(p);
        if (!c || !expect_kw(p, "then", "expected 'then'")) {
            bad = 1;
            skip_line(p);
        }
        s->conds[s->cond_count] = c;
        parse_block(p, &s->blocks[s->cond_count]);
        s->cond_count++;
        if (is_kw(p, "elif")) {
            p->failed = 0;
            continue;
        }
        break;
    }
    if (is_kw(p, "else")) {
        s->has_else = 1;
        s->else_line = cur(p)->line;
        next(p);
        parse_block(p, &s->else_block);
    }
    return close_block(p, &s->end_line) && !bad ? s : 0;
}

static int arm_index(const char *w) {
    if (!strcmp(w, "less") || !strcmp(w, "false")) return 0;
    if (!strcmp(w, "equal") || !strcmp(w, "unknown")) return 1;
    if (!strcmp(w, "greater") || !strcmp(w, "true")) return 2;
    return -1;
}

static stmt *parse_when(parser *p) {
    stmt *s = new_stmt(p, S_WHEN);
    next(p);
    s->value = parse_expr(p);
    int bad = 0;
    if (!s->value || !expect_kw(p, "is", "expected 'is'")) {
        bad = 1;
        skip_line(p);
    }
    for (;;) {
        while (cur(p)->kind == K_NEWLINE) next(p);
        if (is_kw(p, "end")) break;
        int arm = cur(p)->kind == K_KEYWORD ? arm_index(cur(p)->text) : -1;
        p->failed = 0;
        if (arm < 0) {
            error(p, "expected an arm (less, equal or greater) or 'end'");
            skip_line(p);
            bad = 1;
            if (cur(p)->kind == K_EOF) break;
            continue;
        }
        if (s->arm_present[arm]) {
            error(p, "this arm is already given");
            bad = 1;
        }
        s->arm_present[arm] = 1;
        s->arm_lines[arm] = cur(p)->line;
        next(p);
        if (!expect_op(p, ":", "expected ':'")) {
            bad = 1;
            skip_line(p);
        }
        parse_block(p, &s->arms[arm]);
        if (cur(p)->kind == K_EOF) break;
    }
    return close_block(p, &s->end_line) && !bad ? s : 0;
}

static stmt *parse_loop_body(parser *p, stmt *s, int ok) {
    if (ok && !expect_kw(p, "do", "expected 'do'")) ok = 0;
    if (!ok) skip_line(p);
    s->blocks = tm_arena_alloc(sizeof(block));
    parse_block(p, &s->blocks[0]);
    return close_block(p, &s->end_line) && ok ? s : 0;
}

static stmt *parse_stmt(parser *p) {
    if (is_kw(p, "var")) {
        stmt *s = new_stmt(p, S_VAR);
        return parse_var(p, &s->var) ? s : 0;
    }
    if (is_kw(p, "if")) return parse_if(p);
    if (is_kw(p, "when")) return parse_when(p);
    if (is_kw(p, "while")) {
        stmt *s = new_stmt(p, S_WHILE);
        next(p);
        s->value = parse_expr(p);
        return parse_loop_body(p, s, s->value != 0);
    }
    if (is_kw(p, "for")) {
        stmt *s = new_stmt(p, S_FOR);
        next(p);
        int ok = 1;
        if (cur(p)->kind != K_NAME) {
            error(p, "expected the loop variable");
            ok = 0;
        } else {
            s->target = new_expr(cur(p), X_NAME);
            strcpy(s->target->name, cur(p)->text);
            next(p);
        }
        ok = ok && expect_op(p, "=", "expected '='") && (s->from = parse_expr(p)) && expect_kw(p, "to", "expected 'to'") &&
             (s->to = parse_expr(p));
        if (ok && is_kw(p, "step")) {
            next(p);
            ok = (s->step = parse_expr(p)) != 0;
        }
        return parse_loop_body(p, s, ok);
    }
    if (is_kw(p, "return")) {
        stmt *s = new_stmt(p, S_RETURN);
        next(p);
        if (!at_line_end(p) && !is_terminator(p) && !(s->value = parse_expr(p))) return 0;
        return s;
    }
    if (is_kw(p, "break") || is_kw(p, "continue")) {
        stmt *s = new_stmt(p, is_kw(p, "break") ? S_BREAK : S_CONTINUE);
        next(p);
        return s;
    }
    if (cur(p)->kind == K_NAME) {
        stmt *s = new_stmt(p, S_ASSIGN);
        token *n = ahead(p, 1);
        if (n->kind == K_PUNCT && n->text[0] == '(') {
            s->kind = S_CALL;
            s->value = parse_primary(p);
            return s->value ? s : 0;
        }
        s->target = parse_primary(p);
        if (!s->target) return 0;
        static const char *const ASSIGN[] = {"=",  "+=",  "-=",  "*=",  "/=",  "%=",  "&=", "|=",
                                             "^=", "~&=", "~|=", "**=", "/%=", "/+=", 0};
        if (!op_in(p, ASSIGN)) {
            error(p, "expected an assignment or a call");
            return 0;
        }
        strcpy(s->op, cur(p)->text);
        next(p);
        s->value = parse_expr(p);
        return s->value ? s : 0;
    }
    error(p, "expected a statement");
    return 0;
}

static int parse_func_header(parser *p, decl *d);

static decl *parse_func(parser *p) {
    decl *d = tm_arena_alloc(sizeof *d);
    d->kind = D_FUNC;
    next(p);
    int ok = parse_func_header(p, d);
    if (!ok) skip_line(p);
    parse_block(p, &d->body);
    p->failed = 0;
    if (!is_kw(p, "end")) {
        error(p, "expected 'end'");
        return ok ? d : 0;
    }
    d->end_line = cur(p)->line;
    next(p);
    if (!ok) p->failed = 1;
    return ok ? d : 0;
}

static int parse_func_header(parser *p, decl *d) {
    if (!parse_name(p, d->name, &d->line, &d->column)) return 0;
    if (!expect_punct(p, '(', "expected '('")) return 0;
    if (!is_punct(p, ')')) {
        for (;;) {
            param pa;
            memset(&pa, 0, sizeof pa);
            if (!parse_name(p, pa.name, &pa.line, &pa.column)) return 0;
            if (!expect_op(p, ":", "expected ':' and a type")) return 0;
            if (!parse_type(p, &pa.type, 1)) return 0;
            if (d->param_count == MAX_PARAMS) {
                tm_diag(p->result, pa.line, pa.column, "a function takes at most %d parameters", MAX_PARAMS);
                p->failed = 1;
                return 0;
            }
            d->params[d->param_count++] = pa;
            if (is_punct(p, ',')) {
                next(p);
                continue;
            }
            break;
        }
    }
    if (!expect_punct(p, ')', "expected ',' or ')'")) return 0;
    if (is_op(p, ":")) {
        next(p);
        if (!(d->result = parse_base(p))) return 0;
    }
    if (!at_line_end(p)) {
        error(p, "expected the end of the line");
        return 0;
    }
    return 1;
}

void tm_parse_program(const char *src, size_t length, program *prog, truman_result *result) {
    parser p;
    memset(&p, 0, sizeof p);
    p.result = result;
    lexer lx;
    tm_lexer_init(&lx, src, length, result);
    int capacity = 256;
    p.toks = malloc(sizeof(token) * (size_t)capacity);
    for (;;) {
        if (p.count == capacity) p.toks = realloc(p.toks, sizeof(token) * (size_t)(capacity *= 2));
        token t = tm_lexer_next(&lx);
        p.toks[p.count++] = t;
        if (t.kind == K_EOF) break;
    }
    int items = 16;
    prog->items = tm_arena_alloc(sizeof(decl *) * (size_t)items);
    prog->count = 0;
    for (;;) {
        while (cur(&p)->kind == K_NEWLINE) next(&p);
        if (cur(&p)->kind == K_EOF) break;
        p.failed = 0;
        decl *d = 0;
        if (is_kw(&p, "const")) {
            d = tm_arena_alloc(sizeof *d);
            d->kind = D_CONST;
            next(&p);
            if (parse_name(&p, d->name, &d->line, &d->column) && expect_op(&p, "=", "expected '='"))
                d->value = parse_expr(&p);
            if (!d->value) d = 0;
        } else if (is_kw(&p, "var")) {
            d = tm_arena_alloc(sizeof *d);
            d->kind = D_VAR;
            if (parse_var(&p, &d->var)) {
                strcpy(d->name, d->var.name);
                d->line = d->var.line;
                d->column = d->var.column;
            } else {
                d = 0;
            }
        } else if (is_kw(&p, "func")) {
            d = parse_func(&p);
        } else {
            error(&p, "expected const, var or func");
        }
        if (d && !at_line_end(&p)) error(&p, "expected the end of the line");
        if (p.failed) skip_line(&p);
        if (!d) continue;
        if (prog->count == items) {
            decl **bigger = tm_arena_alloc(sizeof(decl *) * (size_t)(items *= 2));
            memcpy(bigger, prog->items, sizeof(decl *) * (size_t)prog->count);
            prog->items = bigger;
        }
        prog->items[prog->count++] = d;
    }
    free(p.toks);
}
