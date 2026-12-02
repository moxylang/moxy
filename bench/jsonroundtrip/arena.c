/* JSON round trip: build a document, serialize it, parse it back, serialize again, compare.
   Minimal JSON: no whitespace, no string escapes, integer numbers only.
   main.c with a bump arena per round: what a round allocates is reset at once instead
   of freed piece by piece. The ceiling for gate.mxy. */
#define _POSIX_C_SOURCE 200809L  /* strndup and strdup under -std=c11 on glibc */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Json Json;
struct Json {
    int kind;       /* 0 null, 1 true, 2 false, 3 number, 4 string, 5 array, 6 object */
    long num;
    char *str;
    Json **items;
    char **keys;
    int len, cap;
};

/* the arena: everything parse and serialize allocate in a round */
static char *arena;
static size_t used, cap;

static void *amalloc(size_t n) {
    n = (n + 15) & ~(size_t)15;
    if (used + n > cap) abort();
    void *p = arena + used;
    used += n;
    return p;
}
static void *acalloc(size_t n) { return memset(amalloc(n), 0, n); }
static void *arealloc(void *p, size_t old, size_t n) {
    void *q = amalloc(n);
    if (p) memcpy(q, p, old);
    return q;
}
static char *astrndup(const char *s, size_t n) {
    char *p = amalloc(n + 1);
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}
static char *astrdup(const char *s) { return astrndup(s, strlen(s)); }

static Json *mk(int kind) { (void)kind; return acalloc(sizeof(Json)); }

static Json *leaf(int kind) { Json *j = mk(kind); j->kind = kind; return j; }
static Json *number(long n) { Json *j = leaf(3); j->num = n; return j; }
static Json *text(const char *s) { Json *j = leaf(4); j->str = astrdup(s); return j; }

static void add(Json *j, const char *key, Json *v) {
    if (j->len == j->cap) {
        int old = j->cap;
        j->cap = j->cap ? j->cap * 2 : 4;
        j->items = arealloc(j->items, sizeof(Json *) * (size_t)old, sizeof(Json *) * (size_t)j->cap);
        if (j->kind == 6) j->keys = arealloc(j->keys, sizeof(char *) * (size_t)old, sizeof(char *) * (size_t)j->cap);
    }
    if (j->kind == 6) j->keys[j->len] = astrdup(key);
    j->items[j->len++] = v;
}

static Json *record(int i) {
    char buf[64];
    Json *tags = leaf(5);
    for (int t = 0; t <= i % 5; t++) {
        snprintf(buf, sizeof buf, "tag%d", (i + t) % 17);
        add(tags, NULL, text(buf));
    }
    Json *meta = leaf(6);
    add(meta, "x", leaf(0));
    add(meta, "y", number(i * 31 % 1000));

    Json *obj = leaf(6);
    add(obj, "id", number(i));
    snprintf(buf, sizeof buf, "item number %d", i);
    add(obj, "name", text(buf));
    add(obj, "ok", leaf(i % 3 == 0 ? 1 : 2));
    add(obj, "score", number(i * 7 - 1000));
    add(obj, "tags", tags);
    add(obj, "meta", meta);
    return obj;
}

typedef struct { char *p; size_t len, cap; } Buf;
static Buf out;

static void put(const char *s, size_t n) {
    if (out.len + n + 1 > out.cap) {
        out.cap = (out.cap + n + 1) * 2;
        out.p = realloc(out.p, out.cap);
    }
    memcpy(out.p + out.len, s, n);
    out.len += n;
    out.p[out.len] = 0;
}
static void puts_(const char *s) { put(s, strlen(s)); }

static void write(Json *j) {
    char buf[32];
    switch (j->kind) {
    case 0: puts_("null"); break;
    case 1: puts_("true"); break;
    case 2: puts_("false"); break;
    case 3: snprintf(buf, sizeof buf, "%ld", j->num); puts_(buf); break;
    case 4: puts_("\""); puts_(j->str); puts_("\""); break;
    case 5:
        puts_("[");
        for (int i = 0; i < j->len; i++) { if (i) puts_(","); write(j->items[i]); }
        puts_("]");
        break;
    default:
        puts_("{");
        for (int i = 0; i < j->len; i++) {
            if (i) puts_(",");
            puts_("\""); puts_(j->keys[i]); puts_("\":");
            write(j->items[i]);
        }
        puts_("}");
    }
}

static char *serialize(Json *j) {
    out.len = 0;
    put("", 0);
    write(j);
    return astrdup(out.p);
}

static const char *src;
static long pos;

static char *quoted(void) {
    pos++;
    long start = pos;
    while (src[pos] != '"') pos++;
    char *s = astrndup(src + start, (size_t)(pos - start));
    pos++;
    return s;
}

static Json *value(void) {
    char c = src[pos];
    if (c == 'n') { pos += 4; return leaf(0); }
    if (c == 't') { pos += 4; return leaf(1); }
    if (c == 'f') { pos += 5; return leaf(2); }
    if (c == '"') { char *s = quoted(); Json *j = leaf(4); j->str = s; return j; }
    if (c == '[') {
        Json *a = leaf(5);
        pos++;
        if (src[pos] == ']') { pos++; return a; }
        for (;;) {
            add(a, NULL, value());
            char d = src[pos++];
            if (d == ']') break;
        }
        return a;
    }
    if (c == '{') {
        Json *o = leaf(6);
        pos++;
        if (src[pos] == '}') { pos++; return o; }
        for (;;) {
            char *k = quoted();
            pos++;
            add(o, k, value());
            char d = src[pos++];
            if (d == '}') break;
        }
        return o;
    }
    long sign = 1;
    if (c == '-') { sign = -1; pos++; }
    long n = 0;
    while (src[pos] >= '0' && src[pos] <= '9') { n = n * 10 + (src[pos] - '0'); pos++; }
    return number(sign * n);
}

static Json *parse(const char *s) {
    src = s;
    pos = 0;
    return value();
}

int main(void) {
    cap = (size_t)64 << 20;
    arena = malloc(cap);
    Json *doc = leaf(5);
    for (int i = 0; i < 2000; i++) add(doc, NULL, record(i));

    char *first = strdup(serialize(doc));
    used = 0;
    long bytes = 0;
    int same = 1;
    for (int round = 0; round < 40; round++) {
        Json *back = parse(first);
        char *again = serialize(back);
        bytes += (long)strlen(again);
        if (strcmp(again, first) != 0) same = 0;
        used = 0;
    }
    printf("bytes %ld roundtrip %s\n", bytes, same ? "ok" : "MISMATCH");
    free(first);
    free(arena);
    free(out.p);
    return 0;
}
