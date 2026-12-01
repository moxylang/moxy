#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
/* reads NUL-separated inputs from stdin; prints parse result, error offset, prints, minify */
int main(void) {
    static char buf[1 << 24];
    size_t n = fread(buf, 1, sizeof(buf) - 1, stdin);
    buf[n] = 0;
    size_t i = 0;
    int k = 0;
    while (i < n) {
        char *s = buf + i;
        size_t len = strlen(s);
        const char *end = NULL;
        cJSON *r = cJSON_ParseWithOpts(s, &end, 0);
        printf("%d: ", k++);
        if (!r) printf("ERR at %ld ep %ld\n", (long)(end - s), (long)(cJSON_GetErrorPtr() - s));
        else {
            char *a = cJSON_PrintUnformatted(r), *b = cJSON_Print(r);
            printf("OK end %ld\n%s\n%s\n", (long)(end - s), a, b);
            cJSON *d = cJSON_Duplicate(r, 1);
            printf("cmp %d %d\n", cJSON_Compare(r, d, 1), cJSON_Compare(r, d, 0));
            cJSON_free(a); cJSON_free(b); cJSON_Delete(r); cJSON_Delete(d);
        }
        cJSON *r2 = cJSON_ParseWithOpts(s, &end, 1);
        printf("strict %s %ld\n", r2 ? "ok" : "err", (long)(end - s));
        cJSON_Delete(r2);
        char *m = strdup(s);
        cJSON_Minify(m);
        printf("min %s\n", m);
        free(m);
        i += len + 1;
    }
    return 0;
}
