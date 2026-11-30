/* selfcompile calibration: a lexer-only pass over src/ in C.
   moxy emit src/main.mxy is timed against this, so the ratio follows the compiler
   and not the machine. Not a compiler: 8 times over, it reads every .mxy file under src/ and
   classifies its bytes into identifiers, numbers, strings and punctuation. */
#define _XOPEN_SOURCE 700
#include <ctype.h>
#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static long tokens;
static long bytes;

static void lex(const char *s, size_t n) {
    size_t i = 0;
    while (i < n) {
        unsigned char c = (unsigned char)s[i];
        if (isspace(c)) { i++; continue; }
        if (c == '/' && i + 1 < n && s[i + 1] == '/') {
            while (i < n && s[i] != '\n') i++;
            continue;
        }
        if (c == '/' && i + 1 < n && s[i + 1] == '*') {
            i += 2;
            while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) i++;
            i += 2;
            continue;
        }
        tokens++;
        if (isalpha(c) || c == '_') {
            while (i < n && (isalnum((unsigned char)s[i]) || s[i] == '_')) i++;
        } else if (isdigit(c)) {
            while (i < n && (isalnum((unsigned char)s[i]) || s[i] == '.')) i++;
        } else if (c == '"' || c == '\'') {
            i++;
            while (i < n && s[i] != c) { if (s[i] == '\\') i++; i++; }
            i++;
        } else {
            i++;
        }
    }
}

static int visit(const char *path, const struct stat *sb, int type, struct FTW *ftw) {
    (void)sb; (void)ftw;
    size_t len = strlen(path);
    if (type != FTW_F || len < 4 || strcmp(path + len - 4, ".mxy") != 0) return 0;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)size + 1);
    size_t got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    lex(buf, got);
    bytes += (long)got;
    free(buf);
    return 0;
}

int main(void) {
    /* enough passes that the run is tens of milliseconds, so process start-up is noise */
    for (int pass = 0; pass < 8; pass++) {
        tokens = 0;
        bytes = 0;
        if (nftw("src", visit, 16, FTW_PHYS) != 0) return 1;
    }
    printf("bytes %ld tokens %ld\n", bytes, tokens);
    return 0;
}
