/* word count: build a text of skewed pseudo-random words, split it, count with a hash table. */
#define _POSIX_C_SOURCE 200809L  /* strndup and strdup under -std=c11 on glibc */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static long next(long x) {
    return (x * 1103515245 + 12345) & 0x7fffffff;
}

typedef struct {
    char *key;
    int count;
} Slot;

static Slot *table;
static size_t cap = 1 << 16;
static size_t used;

static unsigned long hash(const char *s, size_t n) {
    unsigned long h = 1469598103934665603UL;
    for (size_t i = 0; i < n; i++) h = (h ^ (unsigned char)s[i]) * 1099511628211UL;
    return h;
}

static void grow(void) {
    Slot *old = table;
    size_t oldcap = cap;
    cap *= 2;
    table = calloc(cap, sizeof(Slot));
    for (size_t i = 0; i < oldcap; i++) {
        if (!old[i].key) continue;
        size_t j = hash(old[i].key, strlen(old[i].key)) & (cap - 1);
        while (table[j].key) j = (j + 1) & (cap - 1);
        table[j] = old[i];
    }
    free(old);
}

static void add(const char *s, size_t n) {
    if (used * 2 >= cap) grow();
    size_t j = hash(s, n) & (cap - 1);
    while (table[j].key) {
        if (strlen(table[j].key) == n && memcmp(table[j].key, s, n) == 0) {
            table[j].count++;
            return;
        }
        j = (j + 1) & (cap - 1);
    }
    table[j].key = strndup(s, n);
    table[j].count = 1;
    used++;
}

int main(void) {
    int n = 500000;
    long x = 42;
    size_t room = (size_t)n * 12 + 16;
    char *text = malloc(room);
    size_t len = 0;
    for (int i = 0; i < n; i++) {
        x = next(x);
        long a = (x >> 8) % 20000;
        long id = a * a / 20000;
        if (i) text[len++] = ' ';
        len += (size_t)sprintf(text + len, "w%ld", id);
    }
    text[len] = 0;

    table = calloc(cap, sizeof(Slot));
    size_t start = 0;
    for (size_t i = 0; i <= len; i++) {
        if (i == len || text[i] == ' ') {
            add(text + start, i - start);
            start = i + 1;
        }
    }

    long total = 0, best = 0, sumsq = 0;
    for (size_t i = 0; i < cap; i++) {
        if (!table[i].key) continue;
        long v = table[i].count;
        total += v;
        if (v > best) best = v;
        sumsq += v * v;
        free(table[i].key);
    }
    printf("words %ld distinct %zu max %ld sumsq %ld\n", total, used, best, sumsq);
    free(table);
    free(text);
    return 0;
}
