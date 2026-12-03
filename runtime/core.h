/* moxy runtime: core (reference counts, allocation, panics) */
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if (defined(MXY_THREADS) && !defined(_WIN32))
#include <pthread.h>
#endif
#if defined(__TINYC__)
#include <stdatomic.h>
#if !defined(__atomic_exchange_n)
#define __atomic_exchange_n(ptr, val, order) \
    ({ \
        __typeof__(*(ptr)) __mxy_v = (val), __mxy_r; \
        __atomic_exchange((ptr), &__mxy_v, &__mxy_r, (order)); \
        __mxy_r; \
    })
#endif
#if !defined(__atomic_add_fetch)
#define __atomic_add_fetch(ptr, val, order) (__atomic_fetch_add((ptr), (val), (order)) + (val))
#endif
#if !defined(__atomic_sub_fetch)
#define __atomic_sub_fetch(ptr, val, order) (__atomic_fetch_sub((ptr), (val), (order)) - (val))
#endif
#endif
#define MXY_FN static __attribute__((unused))
#define MXY_INLINE static inline __attribute__((unused))
#define MXY_NORETURN __attribute__((noreturn))
#define MXY_COLD(t) __attribute__((noinline, cold)) t
#define MXY_FAIL(t) __attribute__((noinline, cold, noreturn)) t
#if defined(MXY_THREADS)
#define MXY_TLS _Thread_local
#endif
#if !defined(MXY_THREADS)
#define MXY_TLS
#endif
#if !defined(MXY_DEBUG)
#if (defined(__OPTIMIZE__) || defined(NDEBUG))
#define MXY_DEBUG 0
#endif
#endif
#if !defined(MXY_DEBUG)
#if !(defined(__OPTIMIZE__) || defined(NDEBUG))
#define MXY_DEBUG 1
#endif
#endif
#if (MXY_DEBUG)
#define MXY_HERE(loc) (mxy_here = (loc))
#endif
#if !(MXY_DEBUG)
#define MXY_HERE(loc) ((void)0)
#endif
#if defined(MXY_GATES)
#define MXY_GATE_SEE(p, immortal) \
    do { \
        if (__builtin_expect(__atomic_load_n(&mxy_gates_clean, __ATOMIC_RELAXED) != 0, 0) && !(immortal)) mxy_gate_saw(p); \
    } while (0)
#endif
#if !defined(MXY_GATES)
#define MXY_GATE_SEE(p, immortal) ((void)0)
#endif
#define MXY_RC_SHARED ((int64_t)1 << 62)
#if !defined(MXY_GATES)
#define mxy_valloc mxy_alloc
#define mxy_vzalloc mxy_zalloc
#define mxy_vrealloc mxy_realloc
#define mxy_vfree free
#endif
#if (defined(MXY_GATES) && !defined(MXY_GATE_STRESS))
#define mxy_oalloc mxy_vzalloc
#endif
#if !(defined(MXY_GATES) && !defined(MXY_GATE_STRESS))
#if !(defined(MXY_GATES))
#define mxy_oalloc mxy_zalloc
#endif
#endif
#define MXY_DROP_STACK 32768
#define MXY_BUF_ON(arr) {(arr), 0, -(int64_t)sizeof(arr)}
#define MXY_DIRTY_MAX 16
typedef struct mxy_dropjob mxy_dropjob;
typedef struct mxy_drops mxy_drops;
typedef struct mxy_buf mxy_buf;
typedef struct mxy_vw mxy_vw;
typedef struct mxy_dirtyg mxy_dirtyg;
struct mxy_dropjob {
    void *p;
    void (*fn)(void *);
};
struct mxy_drops {
    char *base;
    int64_t len;
    int64_t cap;
    mxy_dropjob *jobs;
};
struct mxy_buf {
    char *data;
    int64_t len;
    int64_t cap;
};
struct mxy_dirtyg {
    void *p;
    const mxy_vw *vw;
};
struct mxy_vw {
    size_t size;
    void (*copy)(void *, const void *);
    void (*drop)(void *);
    bool (*eq)(const void *, const void *);
    uint64_t (*hash)(const void *);
    int (*cmp)(const void *, const void *);
    void (*fmt)(mxy_buf *, const void *, int);
    const char *name;
    void (*share)(const void *);
};
static MXY_TLS const char *mxy_here __attribute__((unused));
#if defined(MXY_GATES)
static int mxy_gates_clean __attribute__((unused));
MXY_FN void mxy_gate_saw(const void *p);
MXY_INLINE int mxy_gate_skip(void *p, void (*fn)(void *));
#endif
MXY_INLINE void mxy_rc_inc(int64_t *rc) {
    int64_t c = __atomic_load_n(rc, __ATOMIC_RELAXED);
    MXY_GATE_SEE(rc, (c < 0));
    if (__builtin_expect((((uint64_t)c) < ((uint64_t)MXY_RC_SHARED)), 1)) ((*rc) = (c + 1));
    else
        if (c >= 0) __atomic_fetch_add(rc, 1, __ATOMIC_RELAXED);
}

MXY_INLINE int mxy_rc_dec(int64_t *rc) {
    int64_t c = __atomic_load_n(rc, __ATOMIC_RELAXED);
    if (__builtin_expect((((uint64_t)c) < ((uint64_t)MXY_RC_SHARED)), 1)) {
        ((*rc) = (c - 1));
        return (c == 1);
    }
    if (c < 0) return 0;
    return (__atomic_sub_fetch(rc, 1, __ATOMIC_ACQ_REL) == MXY_RC_SHARED);
}

MXY_INLINE int64_t mxy_rc_load(int64_t *rc) {
    int64_t c = __atomic_load_n(rc, __ATOMIC_RELAXED);
    return ((c < 0) ? c : (c & (~MXY_RC_SHARED)));
}

MXY_INLINE int mxy_rc_unique(int64_t *rc) {
    return (__atomic_load_n(rc, __ATOMIC_RELAXED) == 1);
}

MXY_INLINE int mxy_rc_shared(int64_t *rc) {
    int64_t c = __atomic_load_n(rc, __ATOMIC_RELAXED);
    return ((c < 0) || (c & MXY_RC_SHARED));
}

#if defined(MXY_CYCLES)
static MXY_TLS void (*mxy_cyc_visit)(void *) __attribute__((unused));
static MXY_TLS int mxy_cyc_held __attribute__((unused));
MXY_FN void mxy_cyc_exit(void);
MXY_FN long long mxy_cycles_collect(void);
#endif
#if !defined(MXY_CYCLES)
MXY_FN long long mxy_cycles_collect(void) {
    return 0;
}

MXY_FN bool mxy_cycles_enabled(void) {
    return false;
}

#endif
MXY_INLINE int mxy_rc_mark(int64_t *rc) {
#ifdef MXY_CYCLES
    if (mxy_cyc_visit) {
        if (mxy_rc_unique(rc)) return 1;
        if (!mxy_rc_shared(rc)) (mxy_cyc_held = 1);
        return 0;
    }
#endif
    if (mxy_rc_shared(rc)) return 0;
    __atomic_fetch_or(rc, MXY_RC_SHARED, __ATOMIC_RELAXED);
    return 1;
}

MXY_INLINE void *mxy_take(void *slot) {
    void *v;
    memcpy((&v), slot, sizeof(v));
    memset(slot, 0, sizeof(v));
    return v;
}

#if defined(MXY_THREADS)
static MXY_TLS void *mxy_catching __attribute__((unused));
static int64_t mxy_caught __attribute__((unused));
MXY_FN void mxy_catch_panic(const char *where, const char *msg);
#endif
MXY_FN MXY_NORETURN void mxy_panic(const char *where, const char *fmt, ...) {
    va_list ap;
#ifdef MXY_THREADS
    if (mxy_catching) {
        char small[512];
        va_start(ap, fmt);
        int n = vsnprintf(small, sizeof(small), fmt, ap);
        va_end(ap);
        char *text = small;
        if ((n >= ((int)sizeof(small))) && ((text = ((char *)malloc((((size_t)n) + 1)))) != NULL)) {
            va_start(ap, fmt);
            vsnprintf(text, (((size_t)n) + 1), fmt, ap);
            va_end(ap);
        }
        mxy_catch_panic(where, (text ? text : small));
    }
#endif
    fflush(stdout);
    va_start(ap, fmt);
    fputs("panic: ", stderr);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    if (where) fprintf(stderr, "\n  at %s", where);
    fputc('\n', stderr);
    exit(101);
}

MXY_FN void *mxy_unwrap(void *p, const char *where, const char *what) {
    if (!p) mxy_panic(where, "unwrapped a null %s", what);
    return p;
}

MXY_FN void *mxy_alloc(size_t n) {
    void *p = malloc((n ? n : 1));
    if (!p) mxy_panic(NULL, "out of memory");
    return p;
}

MXY_FN void *mxy_zalloc(size_t n) {
    void *p = calloc(1, (n ? n : 1));
    if (!p) mxy_panic(NULL, "out of memory");
    return p;
}

MXY_FN void *mxy_realloc(void *p, size_t n) {
    void *q = realloc(p, (n ? n : 1));
    if (!q) mxy_panic(NULL, "out of memory");
    return q;
}

#if defined(MXY_GATES)
MXY_FN void *mxy_valloc(size_t n);
MXY_FN void *mxy_vzalloc(size_t n);
MXY_FN void *mxy_vrealloc(void *p, size_t n);
MXY_INLINE void mxy_vfree(void *p);
#endif
#if !(defined(MXY_GATES) && !defined(MXY_GATE_STRESS))
#if (defined(MXY_GATES))
MXY_FN void mxy_gate_adopted(void);
MXY_FN void *mxy_oalloc(size_t n) {
    mxy_gate_adopted();
    return mxy_zalloc(n);
}

#endif
#endif
static MXY_TLS mxy_drops mxy_dropping __attribute__((unused));
MXY_FN void mxy_drop_slow(mxy_drops *d, void *p, void (*fn)(void *)) {
    if (d->base) {
        if (d->len == d->cap) {
            (d->cap = (d->cap ? (d->cap * 2) : 64));
            (d->jobs = ((mxy_dropjob *)mxy_realloc(d->jobs, (((size_t)d->cap) * sizeof(mxy_dropjob)))));
        }
        (d->jobs[(d->len++)] = ((mxy_dropjob){p, fn}));
        return;
    }
    (d->base = ((char *)__builtin_frame_address(0)));
    (fn)(p);
    if (d->cap) {
        while (d->len) {
            mxy_dropjob j = d->jobs[(--d->len)];
            (j.fn)(j.p);
        }
        free(d->jobs);
        (d->jobs = NULL);
        (d->cap = 0);
    }
    (d->base = NULL);
}

MXY_INLINE void mxy_deep(mxy_drops *d, void *p, void (*fn)(void *)) {
    if (__builtin_expect(((((uintptr_t)d->base) - ((uintptr_t)__builtin_frame_address(0))) <= MXY_DROP_STACK), 1)) (fn)(p);
    else
        mxy_drop_slow(d, p, fn);
}

MXY_INLINE void mxy_drop_deep(void *p, void (*fn)(void *)) {
#ifdef MXY_GATES
    if (__builtin_expect((__atomic_load_n((&mxy_gates_clean), __ATOMIC_RELAXED) != 0), 0) && mxy_gate_skip(p, fn)) return;
#endif
    mxy_deep((&mxy_dropping), p, fn);
}

static MXY_TLS mxy_drops mxy_sharing __attribute__((unused));
static MXY_TLS const char *mxy_share_why __attribute__((unused));
MXY_INLINE void mxy_share_deep(void *p, void (*fn)(void *)) {
    mxy_deep((&mxy_sharing), p, fn);
}

MXY_INLINE const char *mxy_share_enter(const char *why) {
    const char *prev = mxy_share_why;
    (mxy_share_why = why);
    return prev;
}

MXY_INLINE void mxy_share_leave(const char *prev) {
    (mxy_share_why = prev);
}

MXY_INLINE uint64_t mxy_hash_u64(uint64_t x) {
    (x += 0x9e3779b97f4a7c15ull);
    (x = ((x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull));
    (x = ((x ^ (x >> 27)) * 0x94d049bb133111ebull));
    return (x ^ (x >> 31));
}

MXY_INLINE uint64_t mxy_hash_bytes(const void *p, size_t n) {
    const unsigned char *s = ((const unsigned char *)p);
    uint64_t h = (0x9e3779b97f4a7c15ull ^ (((uint64_t)n) * 0xff51afd7ed558ccdull));
    uint64_t w;
    if (n > 8) {
        for (; n > 8; ((s += 8), (n -= 8))) {
            memcpy((&w), s, 8);
            (h = ((h ^ w) * 0xbf58476d1ce4e5b9ull));
            (h ^= (h >> 31));
        }
        memcpy((&w), ((s + n) - 8), 8);
    } else
        if (n >= 4) {
            uint32_t a;
            uint32_t b;
            memcpy((&a), s, 4);
            memcpy((&b), ((s + n) - 4), 4);
            (w = (a | (((uint64_t)b) << 32)));
        } else {
            (w = (n ? ((((uint64_t)s[0]) | (((uint64_t)s[(n >> 1)]) << 8)) | (((uint64_t)s[(n - 1)]) << 16)) : 0));
        }
    (h = ((h ^ w) * 0x94d049bb133111ebull));
    (h ^= (h >> 29));
    (h *= 0xbf58476d1ce4e5b9ull);
    return (h ^ (h >> 32));
}

MXY_INLINE int64_t mxy_buf_room(const mxy_buf *b) {
    return (((b->cap < 0) ? (-b->cap) : b->cap) - b->len);
}

MXY_INLINE void mxy_buf_drop(mxy_buf *b) {
    if (b->cap > 0) free(b->data);
    (b->data = NULL);
    (b->len = (b->cap = 0));
}

MXY_FN void mxy_buf_reserve(mxy_buf *b, int64_t extra) {
    int64_t have = ((b->cap < 0) ? (-b->cap) : b->cap);
    if (((b->len + extra) + 1) <= have) return;
    int64_t cap = ((have > 64) ? have : 64);
    while (cap < ((b->len + extra) + 1)) {
        (cap *= 2);
    }
    if (b->cap < 0) {
        char *p = ((char *)mxy_alloc(((size_t)cap)));
        if (b->len) memcpy(p, b->data, ((size_t)b->len));
        (b->data = p);
    } else {
        (b->data = ((char *)mxy_realloc(b->data, ((size_t)cap))));
    }
    (b->cap = cap);
}

MXY_FN void mxy_buf_put(mxy_buf *b, const char *s, int64_t n) {
    mxy_buf_reserve(b, n);
    memcpy((b->data + b->len), s, ((size_t)n));
    (b->len += n);
    (b->data[b->len] = '\0');
}

MXY_FN void mxy_buf_puts(mxy_buf *b, const char *s) {
    mxy_buf_put(b, (s ? s : "(null)"), ((int64_t)strlen((s ? s : "(null)"))));
}

MXY_FN void mxy_buf_putc(mxy_buf *b, char c) {
    mxy_buf_put(b, (&c), 1);
}

MXY_FN void mxy_buf_printf(mxy_buf *b, const char *fmt, ...) {
    va_list ap;
    va_list cp;
    va_start(ap, fmt);
    va_copy(cp, ap);
    mxy_buf_reserve(b, 32);
    int64_t room = mxy_buf_room(b);
    int n = vsnprintf((b->data + b->len), ((size_t)room), fmt, ap);
    if (n >= room) {
        mxy_buf_reserve(b, n);
        vsnprintf((b->data + b->len), (((size_t)n) + 1), fmt, cp);
    }
    if (n > 0) (b->len += n);
    else
        (b->data[b->len] = '\0');
    va_end(cp);
    va_end(ap);
}

MXY_INLINE void mxy_vw_copy(const mxy_vw *vw, void *dst, const void *src) {
    if (vw->copy) (vw->copy)(dst, src);
    else
        memcpy(dst, src, vw->size);
}

MXY_INLINE void mxy_vw_drop(const mxy_vw *vw, void *p) {
    if (vw->drop) (vw->drop)(p);
}

MXY_INLINE void mxy_vw_share(const mxy_vw *vw, const void *p) {
    if (vw->share) (vw->share)(p);
}

MXY_FN void mxy_vw_share_as(const mxy_vw *vw, const void *p, const char *why) {
    if (!vw->share) return;
    const char *prev = mxy_share_enter(why);
    (vw->share)(p);
    mxy_share_leave(prev);
}

static MXY_TLS mxy_dirtyg mxy_dirty[MXY_DIRTY_MAX] __attribute__((unused));
static MXY_TLS int mxy_ndirty __attribute__((unused));
MXY_FN void mxy_globals_share(void) {
    int n = mxy_ndirty;
    (mxy_ndirty = 0);
    const char *prev = mxy_share_enter(NULL);
    for (int i = 0; i < n; (i++)) mxy_vw_share(mxy_dirty[i].vw, mxy_dirty[i].p);
    mxy_share_leave(prev);
}

MXY_FN void mxy_global_written(void *p, const mxy_vw *vw) {
    for (int i = 0; i < mxy_ndirty; (i++))
        if (mxy_dirty[i].p == p) return;
    if (mxy_ndirty == MXY_DIRTY_MAX) mxy_globals_share();
    (mxy_dirty[(mxy_ndirty++)] = ((mxy_dirtyg){p, vw}));
}

MXY_FN bool mxy_vw_eq(const mxy_vw *vw, const void *a, const void *b) {
    if (vw->eq) return (vw->eq)(a, b);
    return (memcmp(a, b, vw->size) == 0);
}

MXY_FN uint64_t mxy_vw_hash(const mxy_vw *vw, const void *p) {
    if (vw->hash) return (vw->hash)(p);
    return mxy_hash_bytes(p, vw->size);
}

MXY_FN void mxy_vw_fmt(const mxy_vw *vw, mxy_buf *b, const void *p, int nested) {
    if (vw->fmt) (vw->fmt)(b, p, nested);
    else
        mxy_buf_printf(b, "<%s>", (vw->name ? vw->name : "value"));
}

