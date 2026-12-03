#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "proc.h"
#include "scan.h"

char *proc_quote(const char *s) {
    char *out = malloc(strlen(s) * 4 + 3);
    int n = 0;
    out[n++] = '\'';
    for (; *s; s++) {
        if (*s == '\'') { memcpy(out + n, "'\\''", 4); n += 4; }
        else out[n++] = *s;
    }
    out[n++] = '\'';
    out[n] = '\0';
    return out;
}

char *proc_run(const char *cmd, int *status) {
    FILE *p = popen(cmd, "r");
    if (!p) { if (status) *status = -1; return strdup(""); }
    size_t cap = 4096, len = 0;
    char *buf = malloc(cap);
    size_t got;
    while ((got = fread(buf + len, 1, cap - len - 1, p)) > 0) {
        len += got;
        if (cap - len < 2048) { cap *= 2; buf = realloc(buf, cap); }
    }
    buf[len] = '\0';
    int rc = pclose(p);
    if (status) *status = rc;
    return buf;
}

char *proc_read(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)n + 1);
    size_t got = fread(buf, 1, (size_t)n, f);
    buf[got] = '\0';
    fclose(f);
    return buf;
}

const char *proc_base(const char *path) {
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}

/* the buffer, written beside its file under a name of the same kind: a .mxys
   buffer is checked as a script */
char *proc_tmp(const char *uri, const char *content) {
    static int seq;
    char *path = malloc(strlen(uri) + 64);
    size_t n = strlen(uri);
    const char *ext = n > 5 && strcmp(uri + n - 5, ".mxys") == 0 ? "mxys" : "mxy";
    FILE *f = NULL;
    if (strncmp(uri, "file://", 7) == 0) {
        char *p = uri_path(uri);
        char *slash = strrchr(p, '/');
        if (slash) {
            *slash = '\0';
            sprintf(path, "%s/.moxylsp%d_%d.%s", p, (int)getpid(), seq++, ext);
            f = fopen(path, "w");
        }
        free(p);
    }
    if (!f) {
        sprintf(path, "/tmp/moxylsp%d_%d.%s", (int)getpid(), seq++, ext);
        f = fopen(path, "w");
    }
    if (!f) { free(path); return NULL; }
    fputs(content, f);
    fclose(f);
    return path;
}
