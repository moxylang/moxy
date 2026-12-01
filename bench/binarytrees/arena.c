/* binary-trees with a bump arena per short-lived tree: main.c with malloc and
   free replaced by a pointer bump and a reset. The ceiling for gate.mxy. */
#include <stdio.h>
#include <stdlib.h>

typedef struct Tree Tree;
struct Tree {
    Tree *left;
    Tree *right;
};

typedef struct {
    char *base;
    size_t used;
    size_t cap;
} Arena;

static Tree *alloc(Arena *a) {
    if (a->used + sizeof(Tree) > a->cap) abort();
    Tree *t = (Tree *)(a->base + a->used);
    a->used += sizeof(Tree);
    t->left = t->right = NULL;
    return t;
}

static Tree *make(Arena *a, int depth) {
    Tree *t = alloc(a);
    if (depth > 0) {
        t->left = make(a, depth - 1);
        t->right = make(a, depth - 1);
    }
    return t;
}

static long check(Tree *t) {
    if (!t->left) return 1;
    return 1 + check(t->left) + check(t->right);
}

int main(void) {
    int min_depth = 4;
    int max_depth = 16;
    int stretch = max_depth + 1;
    Arena a = {malloc((size_t)1 << 24), 0, (size_t)1 << 24};
    Arena keep = {malloc((size_t)1 << 23), 0, (size_t)1 << 23};
    printf("stretch tree of depth %d check: %ld\n", stretch, check(make(&a, stretch)));
    a.used = 0;

    Tree *long_lived = make(&keep, max_depth);

    for (int d = min_depth; d <= max_depth; d += 4) {
        int iters = 1 << (max_depth - d + min_depth);
        long total = 0;
        for (int i = 0; i < iters; i++) {
            total += check(make(&a, d));
            a.used = 0;
        }
        printf("%d trees of depth %d check: %ld\n", iters, d, total);
    }
    printf("long lived tree of depth %d check: %ld\n", max_depth, check(long_lived));
    free(a.base);
    free(keep.base);
    return 0;
}
