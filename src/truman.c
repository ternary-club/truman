#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"
#include "terry/terry.h"

static int by_position(const void *a, const void *b) {
    const truman_diagnostic *x = a, *y = b;
    if (x->line != y->line) return x->line - y->line;
    if (x->column != y->column) return x->column - y->column;
    return strcmp(x->message, y->message);
}

int truman_compile(const char *source, size_t length, truman_result *result) {
    memset(result, 0, sizeof *result);
    char *src = malloc(length + 1);
    memcpy(src, source, length);
    src[length] = 0;
    program prog;
    tm_parse_program(src, length, &prog, result);
    char *terry = tm_generate(&prog, src, result);
    tm_arena_free_all();
    free(src);
    int ok = result->diagnostic_count == 0;
    if (ok) {
        terry_result assembled;
        if (terry_assemble(terry, strlen(terry), &assembled)) {
            result->program = assembled.program;
            memset(&assembled.program, 0, sizeof assembled.program);
        } else {
            for (size_t i = 0; i < assembled.diagnostic_count; i++)
                tm_diag(result, 1, 1, "internal error: generated TERRY line %d:%d: %s", assembled.diagnostics[i].line,
                     assembled.diagnostics[i].column, assembled.diagnostics[i].message);
            ok = 0;
        }
        terry_result_free(&assembled);
    }
    result->terry = terry;
    qsort(result->diagnostics, result->diagnostic_count, sizeof *result->diagnostics, by_position);
    return ok;
}

void truman_result_free(truman_result *result) {
    tc_program_free(&result->program);
    for (size_t i = 0; i < result->diagnostic_count; i++) free(result->diagnostics[i].message);
    free(result->diagnostics);
    free(result->terry);
    memset(result, 0, sizeof *result);
}
