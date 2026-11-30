#ifndef TRUMAN_TRUMAN_H
#define TRUMAN_TRUMAN_H

#include <stddef.h>

#include "ternary/ter.h"

typedef struct {
    int line;
    int column;
    char *message;
} truman_diagnostic;

typedef struct {
    char *terry;
    tc_program program;
    truman_diagnostic *diagnostics;
    size_t diagnostic_count;
} truman_result;

int truman_compile(const char *source, size_t length, truman_result *result);
void truman_result_free(truman_result *result);

#endif
