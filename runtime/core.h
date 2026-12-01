/* moxy runtime: core (reference counts, allocation, panics) */
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(MXY_THREADS) && !defined(_WIN32)
#include <pthread.h>
#endif

/* tcc (the fast path of `moxy run`, src/cli/tcc.mxy) has the generic __atomic
   builtins and the _n forms in its <stdatomic.h>, but not every _n form the
   runtime uses: these fill the gap with the generic ones */
#ifdef __TINYC__
#include <stdatomic.h>
#ifndef __atomic_exchange_n
#define __atomic_exchange_n(ptr, val, order) \
    ({ \
        __typeof__(*(ptr)) __mxy_v = (val), __mxy_r; \
        __atomic_exchange((ptr), &__mxy_v, &__mxy_r, (order)); \
        __mxy_r; \
    })
#endif
#ifndef __atomic_add_fetch
#define __atomic_add_fetch(ptr, val, order) (__atomic_fetch_add((ptr), (val), (order)) + (val))
#endif
#ifndef __atomic_sub_fetch
#define __atomic_sub_fetch(ptr, val, order) (__atomic_fetch_sub((ptr), (val), (order)) - (val))
#endif
#endif

#define MXY_FN static __attribute__((unused))
#define MXY_INLINE static inline __attribute__((unused))
#define MXY_NORETURN __attribute__((noreturn))

/* per-thread runtime state is thread-local only in programs that start threads */
#ifdef MXY_THREADS
#define MXY_TLS _Thread_local
#else
#define MXY_TLS
#endif

/* debug builds: unoptimized and without NDEBUG, unless MXY_DEBUG is given */
#ifndef MXY_DEBUG
#if defined(__OPTIMIZE__) || defined(NDEBUG)
#define MXY_DEBUG 0
#else
#define MXY_DEBUG 1
#endif
#endif

/* the statement running now, reported if the program faults. Debug builds
   only: generated code calls MXY_HERE("file.mxy:line:col") per statement */
static MXY_TLS const char *mxy_here __attribute__((unused));
#if MXY_DEBUG
#define MXY_HERE(loc) (mxy_here = (loc))
#else
#define MXY_HERE(loc) ((void)0)
#endif

/* gates (runtime/arena.h): while a gate that holds nothing older than itself
   is open on any thread, retains look at what they retain, since a reference
   to something older ends that (mxy_gate_saw); drops of such a gate's values
   can wait (mxy_gate_skip) */
#ifdef MXY_GATES
static int mxy_gates_clean __attribute__((unused));
MXY_FN void mxy_gate_saw(const void *p);
MXY_INLINE int mxy_gate_skip(void *p, void (*fn)(void *));
#define MXY_GATE_SEE(p, immortal) \
    do { \
        if (__builtin_expect(__atomic_load_n(&mxy_gates_clean, __ATOMIC_RELAXED) != 0, 0) && !(immortal)) mxy_gate_saw(p); \
    } while (0)
#else
#define MXY_GATE_SEE(p, immortal) ((void)0)
#endif

/* Reference counts. A count word below zero marks an immortal value (literals,
   statics): it never changes. MXY_RC_SHARED marks a value other threads can
   reach: a channel, or anything that crossed into a future, a channel or a
   shared object (mxy_share_*, below). Only those are counted with atomics;
   every other count is a plain load and store, since one thread owns it. A
   value is marked before it crosses, by the thread that owns it, and the
   crossing itself (the task queue, the channel's lock) publishes the mark. */
#define MXY_RC_SHARED ((int64_t)1 << 62)

MXY_INLINE void mxy_rc_inc(int64_t *rc) {
    int64_t c = __atomic_load_n(rc, __ATOMIC_RELAXED);
    MXY_GATE_SEE(rc, c < 0);
    if (__builtin_expect((uint64_t)c < (uint64_t)MXY_RC_SHARED, 1)) *rc = c + 1;
    else if (c >= 0) __atomic_fetch_add(rc, 1, __ATOMIC_RELAXED);
}

/* true when this was the last reference */
MXY_INLINE int mxy_rc_dec(int64_t *rc) {
    int64_t c = __atomic_load_n(rc, __ATOMIC_RELAXED);
    if (__builtin_expect((uint64_t)c < (uint64_t)MXY_RC_SHARED, 1)) {
        *rc = c - 1;
        return c == 1;
    }
    if (c < 0) return 0;
    return __atomic_sub_fetch(rc, 1, __ATOMIC_ACQ_REL) == MXY_RC_SHARED;
}

/* references held, without the shared mark; negative when immortal */
MXY_INLINE int64_t mxy_rc_load(int64_t *rc) {
    int64_t c = __atomic_load_n(rc, __ATOMIC_RELAXED);
    return c < 0 ? c : c & ~MXY_RC_SHARED;
}

/* held only here and by no other thread: safe to change in place. A shared
   value never is, even with one reference left: copy-on-write gives the
   writer an unshared copy, so what other threads were handed never changes.
   (An unshared count is only this thread's, so no ordering is needed) */
MXY_INLINE int mxy_rc_unique(int64_t *rc) { return __atomic_load_n(rc, __ATOMIC_RELAXED) == 1; }

MXY_INLINE int mxy_rc_shared(int64_t *rc) {
    int64_t c = __atomic_load_n(rc, __ATOMIC_RELAXED);
    return c < 0 || (c & MXY_RC_SHARED);
}

/* --cycles (cycle.h): while the collector walks an object's fields with the
   share helpers, a value is looked into instead of marked, and only when this
   thread holds it once (what else holds it is outside what the walk can see;
   mxy_cyc_held notes that, so the collector looks again later) */
#ifdef MXY_CYCLES
static MXY_TLS void (*mxy_cyc_visit)(void *obj) __attribute__((unused));
static MXY_TLS int mxy_cyc_held __attribute__((unused));
MXY_FN void mxy_cyc_exit(void);
MXY_FN long long mxy_cycles_collect(void);
#else
/* std/cycles in a program built without the collector */
MXY_FN long long mxy_cycles_collect(void) { return 0; }
MXY_FN bool mxy_cycles_enabled(void) { return false; }
#endif

/* marks the count shared; true if it wasn't (so what it holds needs marking too) */
MXY_INLINE int mxy_rc_mark(int64_t *rc) {
#ifdef MXY_CYCLES
    if (mxy_cyc_visit) {
        if (mxy_rc_unique(rc)) return 1;
        if (!mxy_rc_shared(rc)) mxy_cyc_held = 1;
        return 0;
    }
#endif
    if (mxy_rc_shared(rc)) return 0;
    __atomic_fetch_or(rc, MXY_RC_SHARED, __ATOMIC_RELAXED);
    return 1;
}

/* a variable's last use hands its reference on (ownership inference): reads the
   pointer and leaves NULL behind, so the variable's own release does nothing */
MXY_INLINE void *mxy_take(void *slot) {
    void *v;
    memcpy(&v, slot, sizeof v);
    memset(slot, 0, sizeof v);
    return v;
}

/* the panic boundary in force on this thread (runtime/catch.h): an actor
   message, a spawn block or a parallel loop's chunk, where a panic fails that
   work instead of ending the program */
#ifdef MXY_THREADS
static MXY_TLS void *mxy_catching __attribute__((unused));
static int64_t mxy_caught __attribute__((unused)); /* panics caught so far, for the leak report */
MXY_FN void mxy_catch_panic(const char *where, const char *msg);
#endif

MXY_FN MXY_NORETURN void mxy_panic(const char *where, const char *fmt, ...) {
    va_list ap;
#ifdef MXY_THREADS
    if (mxy_catching) {
        char small[512];
        va_start(ap, fmt);
        int n = vsnprintf(small, sizeof small, fmt, ap);
        va_end(ap);
        char *text = small;
        if (n >= (int)sizeof small && (text = (char *)malloc((size_t)n + 1)) != NULL) {
            va_start(ap, fmt);
            vsnprintf(text, (size_t)n + 1, fmt, ap);
            va_end(ap);
        }
        mxy_catch_panic(where, text ? text : small);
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

/* x! on an optional stored as a pointer: the pointer, or a panic naming its type */
MXY_FN void *mxy_unwrap(void *p, const char *where, const char *what) {
    if (!p) mxy_panic(where, "unwrapped a null %s", what);
    return p;
}

MXY_FN void *mxy_alloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) mxy_panic(NULL, "out of memory");
    return p;
}

MXY_FN void *mxy_zalloc(size_t n) {
    void *p = calloc(1, n ? n : 1);
    if (!p) mxy_panic(NULL, "out of memory");
    return p;
}

MXY_FN void *mxy_realloc(void *p, size_t n) {
    void *q = realloc(p, n ? n : 1);
    if (!q) mxy_panic(NULL, "out of memory");
    return q;
}

/* Values (strings, lists, maps, objects, closures, dyn boxes) allocate through
   these. In a program that uses `gate { }` (runtime/arena.h) they come from the
   open gate's arena, if any, and a free of gate memory does nothing; otherwise
   they are the four above. The runtime's own bookkeeping (task queues,
   channels, worklists) always uses the heap. */
#ifdef MXY_GATES
MXY_FN void *mxy_valloc(size_t n);
MXY_FN void *mxy_vzalloc(size_t n);
MXY_FN void *mxy_vrealloc(void *p, size_t n);
MXY_INLINE void mxy_vfree(void *p);
#else
#define mxy_valloc mxy_alloc
#define mxy_vzalloc mxy_zalloc
#define mxy_vrealloc mxy_realloc
#define mxy_vfree free
#endif

/* ref struct objects: values, except under --gate-stress, which keeps them on
   the heap so every function body can be a gate. An object made there is
   something older the gate's code holds (runtime/arena.h) */
#if defined(MXY_GATES) && !defined(MXY_GATE_STRESS)
#define mxy_oalloc mxy_vzalloc
#elif defined(MXY_GATES)
MXY_FN void mxy_gate_adopted(void);
MXY_FN void *mxy_oalloc(size_t n) {
    mxy_gate_adopted();
    return mxy_zalloc(n);
}
#else
#define mxy_oalloc mxy_zalloc
#endif

/* Releases that end a value's life run through mxy_drop_deep, so freeing a deep
   structure (a million-node ref chain, lists of lists) can't overflow the stack.
   Drops nest as plain calls until they are MXY_DROP_STACK bytes below the
   outermost one; past that, values wait on a worklist that the outermost drop
   drains. The common case costs one load and one compare. `fn` drops what the
   value holds and frees it. */
#define MXY_DROP_STACK 32768

typedef struct {
    void *p;
    void (*fn)(void *);
} mxy_dropjob;

typedef struct {
    char *base; /* frame of the outermost drop on this thread, or NULL */
    int64_t len;
    int64_t cap;
    mxy_dropjob *jobs;
} mxy_drops;

static MXY_TLS mxy_drops mxy_dropping __attribute__((unused));

MXY_FN void mxy_drop_slow(mxy_drops *d, void *p, void (*fn)(void *)) {
    if (d->base) {
        if (d->len == d->cap) {
            d->cap = d->cap ? d->cap * 2 : 64;
            d->jobs = (mxy_dropjob *)mxy_realloc(d->jobs, (size_t)d->cap * sizeof(mxy_dropjob));
        }
        d->jobs[d->len++] = (mxy_dropjob){p, fn};
        return;
    }
    d->base = (char *)__builtin_frame_address(0);
    fn(p);
    if (d->cap) {
        while (d->len) {
            mxy_dropjob j = d->jobs[--d->len];
            j.fn(j.p);
        }
        free(d->jobs);
        d->jobs = NULL;
        d->cap = 0;
    }
    d->base = NULL;
}

MXY_INLINE void mxy_deep(mxy_drops *d, void *p, void (*fn)(void *)) {
    /* with no outermost call, base - sp wraps around and takes the slow path */
    if (__builtin_expect((uintptr_t)d->base - (uintptr_t)__builtin_frame_address(0) <= MXY_DROP_STACK, 1)) fn(p);
    else mxy_drop_slow(d, p, fn);
}

MXY_INLINE void mxy_drop_deep(void *p, void (*fn)(void *)) {
#ifdef MXY_GATES
    if (__builtin_expect(__atomic_load_n(&mxy_gates_clean, __ATOMIC_RELAXED) != 0, 0) && mxy_gate_skip(p, fn)) return;
#endif
    mxy_deep(&mxy_dropping, p, fn);
}

/* Marking a value shared walks what it holds the same way, on a worklist of
   its own (a Drop that starts a future marks while a drop is running). The
   walk stops at values already marked, so each value is walked once in its
   life. `mxy_share_why` names the crossing in progress, for the panic when it
   reaches a plain ref struct (through a closure or a dyn value, which the
   compiler can't see into); NULL while re-marking a global. */
static MXY_TLS mxy_drops mxy_sharing __attribute__((unused));
static MXY_TLS const char *mxy_share_why __attribute__((unused));

MXY_INLINE void mxy_share_deep(void *p, void (*fn)(void *)) { mxy_deep(&mxy_sharing, p, fn); }

/* names the crossing for the walks that follow; returns the one to restore */
MXY_INLINE const char *mxy_share_enter(const char *why) {
    const char *prev = mxy_share_why;
    mxy_share_why = why;
    return prev;
}

MXY_INLINE void mxy_share_leave(const char *prev) { mxy_share_why = prev; }

MXY_INLINE uint64_t mxy_hash_u64(uint64_t x) {
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

MXY_INLINE uint64_t mxy_hash_bytes(const void *p, size_t n) {
    const unsigned char *s = (const unsigned char *)p;
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) h = (h ^ s[i]) * 1099511628211ull;
    return h;
}

/* growable byte buffer used for formatting. A negative cap means data is the
   caller's storage (MXY_BUF_ON, a stack array) of -cap bytes, never freed: it
   moves to the heap only if it outgrows that, so a short interpolation
   allocates nothing but its result */
typedef struct {
    char *data;
    int64_t len;
    int64_t cap;
} mxy_buf;

#define MXY_BUF_ON(arr) {(arr), 0, -(int64_t)sizeof(arr)}

MXY_INLINE int64_t mxy_buf_room(const mxy_buf *b) { return (b->cap < 0 ? -b->cap : b->cap) - b->len; }

/* frees the heap storage, if any (a buffer on the caller's storage has none) */
MXY_INLINE void mxy_buf_drop(mxy_buf *b) {
    if (b->cap > 0) free(b->data);
    b->data = NULL;
    b->len = b->cap = 0;
}

MXY_FN void mxy_buf_reserve(mxy_buf *b, int64_t extra) {
    int64_t have = b->cap < 0 ? -b->cap : b->cap;
    if (b->len + extra + 1 <= have) return;
    int64_t cap = have > 64 ? have : 64;
    while (cap < b->len + extra + 1) cap *= 2;
    if (b->cap < 0) {
        char *p = (char *)mxy_alloc((size_t)cap);
        if (b->len) memcpy(p, b->data, (size_t)b->len);
        b->data = p;
    } else {
        b->data = (char *)mxy_realloc(b->data, (size_t)cap);
    }
    b->cap = cap;
}

MXY_FN void mxy_buf_put(mxy_buf *b, const char *s, int64_t n) {
    mxy_buf_reserve(b, n);
    memcpy(b->data + b->len, s, (size_t)n);
    b->len += n;
    b->data[b->len] = '\0';
}

MXY_FN void mxy_buf_puts(mxy_buf *b, const char *s) { mxy_buf_put(b, s ? s : "(null)", (int64_t)strlen(s ? s : "(null)")); }

MXY_FN void mxy_buf_putc(mxy_buf *b, char c) { mxy_buf_put(b, &c, 1); }

/* formats into the space already there, and only runs vsnprintf again when it didn't fit */
MXY_FN void mxy_buf_printf(mxy_buf *b, const char *fmt, ...) {
    va_list ap, cp;
    va_start(ap, fmt);
    va_copy(cp, ap);
    mxy_buf_reserve(b, 32);
    int64_t room = mxy_buf_room(b);
    int n = vsnprintf(b->data + b->len, (size_t)room, fmt, ap);
    if (n >= room) {
        mxy_buf_reserve(b, n);
        vsnprintf(b->data + b->len, (size_t)n + 1, fmt, cp);
    }
    if (n > 0) b->len += n;
    else b->data[b->len] = '\0';
    va_end(cp);
    va_end(ap);
}

/* value witness: how to copy, drop, compare, hash and print one value */
typedef struct mxy_vw {
    size_t size;
    void (*copy)(void *dst, const void *src);
    void (*drop)(void *p);
    bool (*eq)(const void *a, const void *b);
    uint64_t (*hash)(const void *p);
    int (*cmp)(const void *a, const void *b);
    void (*fmt)(mxy_buf *b, const void *p, int nested);
    const char *name;
    void (*share)(const void *p); /* marks what the value holds shared; NULL when it holds nothing counted */
} mxy_vw;

MXY_INLINE void mxy_vw_copy(const mxy_vw *vw, void *dst, const void *src) {
    if (vw->copy) vw->copy(dst, src);
    else memcpy(dst, src, vw->size);
}

MXY_INLINE void mxy_vw_drop(const mxy_vw *vw, void *p) {
    if (vw->drop) vw->drop(p);
}

MXY_INLINE void mxy_vw_share(const mxy_vw *vw, const void *p) {
    if (vw->share) vw->share(p);
}

MXY_FN void mxy_vw_share_as(const mxy_vw *vw, const void *p, const char *why) {
    if (!vw->share) return;
    const char *prev = mxy_share_enter(why);
    vw->share(p);
    mxy_share_leave(prev);
}

/* Globals: any thread may read one, so a value stored in a global is marked
   shared too, but not at once: a loop that pushes onto a global list would
   copy it on every push. The writing thread notes the global instead, and
   marks what the noted globals hold at its next crossing (starting a future,
   a channel send or close, the end of a task, leaving a lock), before
   another thread can be told to look. */
#define MXY_DIRTY_MAX 16

typedef struct {
    void *p;
    const mxy_vw *vw;
} mxy_dirtyg;

static MXY_TLS mxy_dirtyg mxy_dirty[MXY_DIRTY_MAX] __attribute__((unused));
static MXY_TLS int mxy_ndirty __attribute__((unused));

MXY_FN void mxy_globals_share(void) {
    int n = mxy_ndirty;
    mxy_ndirty = 0;
    const char *prev = mxy_share_enter(NULL);
    for (int i = 0; i < n; i++) mxy_vw_share(mxy_dirty[i].vw, mxy_dirty[i].p);
    mxy_share_leave(prev);
}

MXY_FN void mxy_global_written(void *p, const mxy_vw *vw) {
    for (int i = 0; i < mxy_ndirty; i++)
        if (mxy_dirty[i].p == p) return;
    if (mxy_ndirty == MXY_DIRTY_MAX) mxy_globals_share();
    mxy_dirty[mxy_ndirty++] = (mxy_dirtyg){p, vw};
}

MXY_FN bool mxy_vw_eq(const mxy_vw *vw, const void *a, const void *b) {
    if (vw->eq) return vw->eq(a, b);
    return memcmp(a, b, vw->size) == 0;
}

MXY_FN uint64_t mxy_vw_hash(const mxy_vw *vw, const void *p) {
    if (vw->hash) return vw->hash(p);
    return mxy_hash_bytes(p, vw->size);
}

MXY_FN void mxy_vw_fmt(const mxy_vw *vw, mxy_buf *b, const void *p, int nested) {
    if (vw->fmt) vw->fmt(b, p, nested);
    else mxy_buf_printf(b, "<%s>", vw->name ? vw->name : "value");
}

