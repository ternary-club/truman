#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "truman/truman.h"

static char *read_all(const char *path, size_t *length) {
    FILE *f = strcmp(path, "-") == 0 ? stdin : fopen(path, "rb");
    if (!f) return 0;
    size_t capacity = 1 << 14, n = 0, got;
    char *data = malloc(capacity);
    while ((got = fread(data + n, 1, capacity - n, f)) > 0) {
        n += got;
        if (n == capacity) data = realloc(data, capacity *= 2);
    }
    if (f != stdin) fclose(f);
    *length = n;
    return data;
}

static void json_escape(FILE *out, const char *s) {
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') fputc('\\', out);
        fputc(*s, out);
    }
}

static char *output_path(const char *input, int replace_extension) {
    size_t n = strlen(input);
    char *out = malloc(n + 5);
    strcpy(out, input);
    if (!replace_extension) return out;
    char *dot = strrchr(out, '.');
    char *slash = strrchr(out, '/');
    if (dot && (!slash || dot > slash)) *dot = 0;
    strcat(out, ".ter");
    return out;
}

static int write_file(const char *path, const void *data, size_t size) {
    FILE *f = strcmp(path, "-") == 0 ? stdout : fopen(path, "wb");
    if (!f) return 0;
    int ok = fwrite(data, 1, size, f) == size;
    if (f != stdout) ok = fclose(f) == 0 && ok;
    return ok;
}

int main(int argc, char **argv) {
    const char *input = 0, *output = 0, *terry = 0;
    int json = 0, check = 0, bad = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) output = argv[++i];
        else if (strcmp(argv[i], "--emit-terry") == 0 && i + 1 < argc) terry = argv[++i];
        else if (strcmp(argv[i], "--json") == 0) json = 1;
        else if (strcmp(argv[i], "--check") == 0) check = 1;
        else if (!input) input = argv[i];
        else bad = 1;
    }
    if (!input || bad) {
        fputs("usage: truman SOURCE.tru [-o OUT.ter] [--emit-terry OUT.try] [--json] [--check]\n", stderr);
        return 2;
    }
    size_t length;
    char *source = read_all(input, &length);
    if (!source) {
        fprintf(stderr, "truman: cannot read %s: %s\n", input, strerror(errno));
        return 2;
    }
    truman_result r;
    int ok = truman_compile(source, length, &r);
    if (json) {
        printf("[");
        for (size_t i = 0; i < r.diagnostic_count; i++) {
            printf("%s{\"line\":%d,\"column\":%d,\"message\":\"", i ? "," : "", r.diagnostics[i].line, r.diagnostics[i].column);
            json_escape(stdout, r.diagnostics[i].message);
            printf("\"}");
        }
        printf("]\n");
    } else {
        for (size_t i = 0; i < r.diagnostic_count; i++)
            fprintf(stderr, "%s:%d:%d: error: %s\n", input, r.diagnostics[i].line, r.diagnostics[i].column, r.diagnostics[i].message);
    }
    int status = ok ? 0 : 1;
    if (ok && !check) {
        if (terry && !write_file(terry, r.terry, strlen(r.terry))) {
            fprintf(stderr, "truman: cannot write %s\n", terry);
            status = 2;
        }
        char *path = output ? output_path(output, 0) : output_path(strcmp(input, "-") == 0 ? "out.tru" : input, 1);
        size_t size;
        unsigned char *bytes = tc_ter_encode(&r.program, &size);
        if (!write_file(path, bytes, size)) {
            fprintf(stderr, "truman: cannot write %s\n", path);
            status = 2;
        }
        free(bytes);
        free(path);
    }
    truman_result_free(&r);
    free(source);
    return status;
}
