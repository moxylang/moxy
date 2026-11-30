/* binary-trees: allocate and walk many short-lived complete trees. */
#include <stdio.h>
#include <stdlib.h>

typedef struct Tree Tree;
struct Tree {
    Tree *left;
    Tree *right;
};

static Tree *make(int depth) {
    Tree *t = calloc(1, sizeof(Tree));
    if (depth > 0) {
        t->left = make(depth - 1);
        t->right = make(depth - 1);
    }
    return t;
}

static long check(Tree *t) {
    if (!t->left) return 1;
    return 1 + check(t->left) + check(t->right);
}

static void drop(Tree *t) {
    if (t->left) {
        drop(t->left);
        drop(t->right);
    }
    free(t);
}

int main(void) {
    int min_depth = 4;
    int max_depth = 16;
    int stretch = max_depth + 1;
    Tree *s = make(stretch);
    printf("stretch tree of depth %d check: %ld\n", stretch, check(s));
    drop(s);

    Tree *long_lived = make(max_depth);

    for (int d = min_depth; d <= max_depth; d += 4) {
        int iters = 1 << (max_depth - d + min_depth);
        long total = 0;
        for (int i = 0; i < iters; i++) {
            Tree *t = make(d);
            total += check(t);
            drop(t);
        }
        printf("%d trees of depth %d check: %ld\n", iters, d, total);
    }
    printf("long lived tree of depth %d check: %ld\n", max_depth, check(long_lived));
    drop(long_lived);
    return 0;
}
