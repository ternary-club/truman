#ifndef TRUMAN_INTERNAL_H
#define TRUMAN_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#include "ternary/big.h"
#include "truman/truman.h"

#define MAX_NAME 48
#define MAX_PARAMS 4

typedef enum { K_EOF, K_NEWLINE, K_NAME, K_KEYWORD, K_NUMBER, K_STRING, K_OP, K_PUNCT, K_BAD } token_kind;

typedef struct {
    token_kind kind;
    int line, column;
    char text[MAX_NAME + 16];
    tc_big number;
    int *chars;
    int char_count;
} token;

typedef struct {
    const char *src;
    size_t length, pos;
    int line, column;
    truman_result *result;
} lexer;

void *tm_arena_alloc(size_t size);
void tm_arena_free_all(void);
char *tm_arena_strdup(const char *s);

void tm_diag(truman_result *result, int line, int column, const char *fmt, ...);
void tm_lexer_init(lexer *lx, const char *src, size_t length, truman_result *result);
token tm_lexer_next(lexer *lx);

typedef enum { B_NONE = 0, B_TRIT = 1, B_TRYTE = 9, B_WORD = 27, B_TRIPLE = 81 } base_type;
typedef enum { SHAPE_SCALAR, SHAPE_ARRAY, SHAPE_REF } shape;

typedef struct {
    base_type base;
    shape shape;
    struct expr *count_expr;
    int64_t count;
} type;

typedef enum { X_NUM, X_STR, X_NAME, X_INDEX, X_CALL, X_UNARY, X_BINARY, X_RAW } expr_kind;

typedef struct expr {
    expr_kind kind;
    int line, column;
    tc_big number;
    int *chars;
    int char_count;
    char name[MAX_NAME + 1];
    char op[8];
    struct expr *a, *b;
    struct expr **args;
    int arg_count;
    const char *raw;
    int raw_width;
} expr;

typedef enum { S_VAR, S_ASSIGN, S_CALL, S_RETURN, S_IF, S_WHEN, S_WHILE, S_FOR, S_BREAK, S_CONTINUE } stmt_kind;

typedef struct stmt stmt;

typedef struct {
    stmt **items;
    int count;
} block;

typedef struct {
    char name[MAX_NAME + 1];
    int line, column;
    type type;
    expr *init;
    expr **init_list;
    int init_count;
    int has_list;
} var_decl;

struct stmt {
    stmt_kind kind;
    int line, column;
    var_decl var;
    expr *target;
    char op[8];
    expr *value;
    expr **conds;
    block *blocks;
    int cond_count;
    block else_block;
    int has_else;
    int *branch_lines;
    int else_line;
    int end_line;
    block arms[3];
    int arm_present[3];
    int arm_lines[3];
    expr *from, *to, *step;
};

typedef struct {
    char name[MAX_NAME + 1];
    int line, column;
    type type;
} param;

typedef enum { D_CONST, D_VAR, D_FUNC } decl_kind;

typedef struct {
    decl_kind kind;
    int line, column;
    var_decl var;
    char name[MAX_NAME + 1];
    expr *value;
    param params[MAX_PARAMS];
    int param_count;
    base_type result;
    block body;
    int end_line;
} decl;

typedef struct {
    decl **items;
    int count;
} program;

void tm_parse_program(const char *src, size_t length, program *prog, truman_result *result);
char *tm_generate(const program *prog, const char *src, truman_result *result);

#endif
