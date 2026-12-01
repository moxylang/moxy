/* The benchmark through cJSON's C API: parse, print compact, delete.
   Built against the original cJSON.c, or against the Moxy port's C API (capi/).
   usage: c <file.json> <rounds> [out.json]: out gets the compact and the
   formatted print of the input, for comparing outputs */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cJSON.h"

static double now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static char *slurp(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *s = malloc((size_t)n + 1);
    if (s && fread(s, 1, (size_t)n, f) != (size_t)n) {
        free(s);
        s = NULL;
    }
    if (s) s[n] = '\0';
    fclose(f);
    return s;
}

int main(int argc, char **argv) {
    if (argc != 3 && argc != 4) {
        fprintf(stderr, "usage: c <file.json> <rounds> [out.json]\n");
        return 2;
    }
    char *text = slurp(argv[1]);
    if (!text) {
        fprintf(stderr, "cannot read %s\n", argv[1]);
        return 1;
    }
    int rounds = atoi(argv[2]);
    double parse = 0, print = 0, drop = 0;
    size_t bytes = 0;
    for (int r = 0; r < rounds; r++) {
        double t0 = now_ms();
        cJSON *root = cJSON_Parse(text);
        double t1 = now_ms();
        if (!root) {
            fprintf(stderr, "parse failed\n");
            return 1;
        }
        char *out = cJSON_PrintUnformatted(root);
        double t2 = now_ms();
        bytes += strlen(out);
        cJSON_free(out);
        cJSON_Delete(root);
        double t3 = now_ms();
        parse += t1 - t0;
        print += t2 - t1;
        drop += t3 - t2;
    }
    if (argc == 4) {
        FILE *f = fopen(argv[3], "wb");
        cJSON *root = cJSON_Parse(text);
        char *compact = cJSON_PrintUnformatted(root);
        char *pretty = cJSON_Print(root);
        if (!f || !compact || !pretty) return 1;
        fprintf(f, "%s\n%s\n", compact, pretty);
        fclose(f);
        cJSON_free(compact);
        cJSON_free(pretty);
        cJSON_Delete(root);
    }
    printf("bytes %zu\n", bytes);
    fprintf(stderr, "parse %.1f ms  print %.1f ms  free %.1f ms\n", parse, print, drop);
    free(text);
    return 0;
}
