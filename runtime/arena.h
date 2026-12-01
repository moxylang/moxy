/* moxy runtime: gate arenas. Only programs that use `gate { ... }` compile this
   (MXY_GATES). While a gate is open, every value the thread allocates comes
   from the gate's arena (mxy_valloc and friends, core.h), and closing the
   gate gives the whole arena back in one step.

   All arenas live in one span of address space reserved at start-up and cut
   into 16 KB slots. mxy_gate_slots maps each slot to the gate that owns it, so
   finding the gate of any pointer, interior pointers included, is a
   subtraction, a compare and a load (mxy_gate_of). Anything outside the span
   (the heap, statics, stacks) is depth 0.

   Gates nest per thread, and a gate's depth is one more than the gate open
   around it. Memory in a deeper gate goes first, so a value may only be stored
   where it lives at least as long: generated code copies it out where it
   would land in something older (runtime/gate.h, "keep").

   Counts on gate values work as they do on the heap (copy-on-write relies on
   them) and drops run, so whatever a gate value holds from outside the gate is
   released; only the memory is never freed block by block.

   A gate is clean while nothing in it holds a reference to anything older
   (the heap, an enclosing gate). The last release of a clean gate's value
   then needn't drop what the value holds: all of it is the gate's and goes
   with it, so mxy_drop_deep logs the drop instead of running it
   (mxy_gate_skip). The first time something older may be stored into the gate
   it turns dirty (mxy_gate_flip) and replays the logged drops, so counts are
   exact from then on. What may store something older: a retain of an older
   value while the gate is the allocation target (mxy_gate_saw, from the
   retain functions), a keep into the gate of an older value (mxy_gate_holds),
   a pop from an older list, and, from generated code, a move out of a
   variable or field declared outside the gate, a weak reference loaded, and
   values that are made on the heap (channels, futures, shared ref structs,
   channel receives). At close, release builds forget the log; debug builds
   replay it, so the leak report counts every object. A program with a Drop
   impl never skips (MXY_GATE_NOSKIP), so user code always runs.

   Debug builds don't reuse a closed gate's memory at once: its pages are made
   inaccessible and its slots point at a record of the gate, so a pointer that
   escaped by mistake faults when it is read (reported by runtime/fault.h with
   the gate's location) and is caught when it is stored or freed. The most
   recent 256 MB stay that way. */
#ifdef MXY_GATES
#if !defined(_WIN32) && (defined(__unix__) || defined(__APPLE__))
#include <sys/mman.h>
#define MXY_GATE_MMAP 1
/* a program's own strict feature macros (_POSIX_C_SOURCE, _XOPEN_SOURCE) hide
   these; their values are fixed per system */
#ifndef MAP_ANONYMOUS
#if defined(MAP_ANON)
#define MAP_ANONYMOUS MAP_ANON
#elif defined(__linux__)
#define MAP_ANONYMOUS 0x20
#else
#define MAP_ANONYMOUS 0x1000
#endif
#endif
#ifndef MAP_NORESERVE
#if defined(__linux__)
#define MAP_NORESERVE 0x4000
#else
#define MAP_NORESERVE 0
#endif
#endif
#ifndef MADV_DONTNEED
#define MADV_DONTNEED 4
int madvise(void *addr, size_t len, int advice);
#endif
#endif

#define MXY_GATE_SLOT_BITS 14
#define MXY_GATE_SLOT ((size_t)1 << MXY_GATE_SLOT_BITS)
#define MXY_GATE_BIG ((size_t)4 << 20)     /* chunks grow by doubling up to this */
#define MXY_GATE_CACHE ((size_t)8 << 20)   /* closed chunks a thread keeps for its next gates */
#define MXY_GATE_KEEP ((size_t)256 << 20)  /* debug: closed memory kept inaccessible */

/* the head of each piece of a gate's arena, at its start */
typedef struct mxy_chunk {
    struct mxy_chunk *next;
    size_t size;
} mxy_chunk;

typedef struct mxy_gate {
    char *top; /* next free byte of the newest chunk */
    char *end;
    mxy_chunk *chunks;      /* newest first */
    struct mxy_gate *prev;  /* the allocation target when it opened: where the values of variables
                               declared outside the block live */
    struct mxy_gate *up;    /* the gate open around it on this thread */
    int depth;              /* 1 + up's; the heap is 0. -1: the record of a closed gate (debug) */
    int pieces;             /* debug record: chunks still inaccessible */
    int arena;              /* an Arena's (std/arena.mxy): left, not closed, when a panic unwinds it */
    const char *loc;        /* the gate's place in the source */
    int dirty;              /* may hold a reference to something older: drops run */
    mxy_dropjob *skipped;   /* drops put off while clean */
    int64_t nskipped, capskipped;
#ifdef MXY_CYCLES
    void *cycroots; /* --cycles: this gate's possible roots, collected when it closes (runtime/cycle.h) */
#endif
} mxy_gate;

static MXY_TLS mxy_gate *mxy_gate_top __attribute__((unused));    /* innermost open gate */
static MXY_TLS mxy_gate *mxy_gate_target __attribute__((unused)); /* where values go; NULL is the heap */

static uintptr_t mxy_gate_lo __attribute__((unused));
static size_t mxy_gate_len __attribute__((unused));
static mxy_gate **mxy_gate_slots __attribute__((unused));

MXY_INLINE int mxy_gate_in_span(const void *p) { return (uintptr_t)p - mxy_gate_lo < mxy_gate_len; }

MXY_FN MXY_NORETURN void mxy_gate_dead(const mxy_gate *g) {
    mxy_panic(mxy_here, "a value from the gate at %s was used after the gate closed; it escaped without being copied out",
              g->loc ? g->loc : "?");
}

/* the open gate that owns p, or NULL for the heap */
MXY_INLINE mxy_gate *mxy_gate_of(const void *p) {
    uintptr_t off = (uintptr_t)p - mxy_gate_lo;
    if (off >= mxy_gate_len) return NULL;
    mxy_gate *g = mxy_gate_slots[off >> MXY_GATE_SLOT_BITS];
#if MXY_DEBUG
    if (g && g->depth < 0) mxy_gate_dead(g);
#endif
    return g;
}

MXY_INLINE int mxy_gate_depth(const mxy_gate *g) { return g ? g->depth : 0; }

/* p lives at least as long as anything in `to` (NULL: the heap) */
MXY_INLINE int mxy_gate_fits(const void *p, const mxy_gate *to) { return mxy_gate_depth(mxy_gate_of(p)) <= mxy_gate_depth(to); }

/* where a value stored at `slot` must live: the gate holding the slot, or the heap */
MXY_INLINE mxy_gate *mxy_gate_at(const void *slot) { return mxy_gate_of(slot); }

/* switches where values are allocated; returns the target to go back to */
MXY_INLINE mxy_gate *mxy_gate_to(mxy_gate *to) {
    mxy_gate *was = mxy_gate_target;
    mxy_gate_target = to;
    return was;
}

MXY_INLINE void mxy_gate_back(mxy_gate *was) { mxy_gate_target = was; }

/* the span, reserved before main: one mapping of address space with nothing
   behind it until a chunk is handed out. Without it, gates allocate on the heap */
static int mxy_gate_lockw __attribute__((unused));
static size_t mxy_gate_used __attribute__((unused));
static mxy_chunk *mxy_gate_spare[48] __attribute__((unused)); /* given back, by size class */

MXY_INLINE void mxy_gate_lock(void) {
    while (__atomic_exchange_n(&mxy_gate_lockw, 1, __ATOMIC_ACQUIRE))
        ;
}

MXY_INLINE void mxy_gate_unlock(void) { __atomic_store_n(&mxy_gate_lockw, 0, __ATOMIC_RELEASE); }

#if defined(_WIN32)
#define MXY_MEM_COMMIT 0x1000UL
#define MXY_MEM_RESERVE 0x2000UL
#define MXY_MEM_DECOMMIT 0x4000UL
#define MXY_PAGE_NOACCESS 0x01UL
#define MXY_PAGE_READWRITE 0x04UL
MXY_FN void *mxy_gate_reserve(size_t n) { return VirtualAlloc(NULL, n, MXY_MEM_RESERVE, MXY_PAGE_NOACCESS); }
MXY_FN void *mxy_gate_table(size_t n) { return VirtualAlloc(NULL, n, MXY_MEM_RESERVE | MXY_MEM_COMMIT, MXY_PAGE_READWRITE); }
MXY_FN int mxy_gate_commit(void *p, size_t n) { return VirtualAlloc(p, n, MXY_MEM_COMMIT, MXY_PAGE_READWRITE) != NULL; }
MXY_FN void mxy_gate_discard(void *p, size_t n) { VirtualFree(p, n, MXY_MEM_DECOMMIT); }
MXY_FN int mxy_gate_protect(void *p, size_t n, int on) {
    unsigned long old;
    if (!on) return VirtualAlloc(p, n, MXY_MEM_COMMIT, MXY_PAGE_READWRITE) != NULL;
    return VirtualProtect(p, n, MXY_PAGE_NOACCESS, &old) != 0;
}
#elif defined(MXY_GATE_MMAP)
MXY_FN void *mxy_gate_reserve(size_t n) {
    void *p = mmap(NULL, n, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    return p == MAP_FAILED ? NULL : p;
}
MXY_FN void *mxy_gate_table(size_t n) {
    void *p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    return p == MAP_FAILED ? NULL : p;
}
MXY_FN int mxy_gate_commit(void *p, size_t n) { return mprotect(p, n, PROT_READ | PROT_WRITE) == 0; }
MXY_FN void mxy_gate_discard(void *p, size_t n) {
#ifdef MADV_FREE
    madvise(p, n, MADV_FREE);
#else
    madvise(p, n, MADV_DONTNEED);
#endif
}
MXY_FN int mxy_gate_protect(void *p, size_t n, int on) { return mprotect(p, n, on ? PROT_NONE : PROT_READ | PROT_WRITE) == 0; }
#else
MXY_FN void *mxy_gate_reserve(size_t n) { (void)n; return NULL; }
MXY_FN void *mxy_gate_table(size_t n) { (void)n; return NULL; }
MXY_FN int mxy_gate_commit(void *p, size_t n) { (void)p; (void)n; return 0; }
MXY_FN void mxy_gate_discard(void *p, size_t n) { (void)p; (void)n; }
MXY_FN int mxy_gate_protect(void *p, size_t n, int on) { (void)p; (void)n; (void)on; return 0; }
#endif

__attribute__((constructor)) static void mxy_gate_init(void) {
    size_t sizes[] = {sizeof(void *) >= 8 ? (size_t)1 << 36 : (size_t)1 << 28, sizeof(void *) >= 8 ? (size_t)1 << 32 : (size_t)1 << 26};
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        void *span = mxy_gate_reserve(sizes[i]);
        if (!span) continue;
        mxy_gate **slots = (mxy_gate **)mxy_gate_table((sizes[i] >> MXY_GATE_SLOT_BITS) * sizeof(mxy_gate *));
        if (!slots) return;
        mxy_gate_slots = slots;
        mxy_gate_lo = (uintptr_t)span;
        mxy_gate_len = sizes[i];
        return;
    }
}

static MXY_TLS mxy_chunk *mxy_gate_cache __attribute__((unused)); /* this thread's closed chunks */
static MXY_TLS size_t mxy_gate_cached __attribute__((unused));

MXY_INLINE size_t mxy_gate_slots_of(const mxy_chunk *c) { return c->size >> MXY_GATE_SLOT_BITS; }

MXY_FN void mxy_gate_claim(mxy_chunk *c, mxy_gate *g) {
    size_t first = ((uintptr_t)c - mxy_gate_lo) >> MXY_GATE_SLOT_BITS, n = mxy_gate_slots_of(c);
    for (size_t i = 0; i < n; i++) mxy_gate_slots[first + i] = g;
}

/* a chunk of at least `need` bytes (head included): this thread's cache first,
   then what other gates gave back, then new address space. NULL once the span
   is used up */
MXY_FN mxy_chunk *mxy_chunk_get(size_t need) {
    for (mxy_chunk **pc = &mxy_gate_cache; *pc; pc = &(*pc)->next) {
        mxy_chunk *c = *pc;
        if (c->size < need) continue;
        *pc = c->next;
        mxy_gate_cached -= c->size;
        return c;
    }
    if (!mxy_gate_len) return NULL;
    int k = 0;
    while ((MXY_GATE_SLOT << k) < need) k++;
    size_t size = MXY_GATE_SLOT << k;
    mxy_gate_lock();
    mxy_chunk *c = mxy_gate_spare[k];
    if (c) {
        mxy_gate_spare[k] = c->next;
    } else if (size <= mxy_gate_len - mxy_gate_used) {
        c = (mxy_chunk *)(mxy_gate_lo + mxy_gate_used);
        mxy_gate_used += size;
    }
    mxy_gate_unlock();
    if (!c) return NULL;
    if (!mxy_gate_commit(c, size)) return NULL;
    c->size = size;
    return c;
}

/* gives a chunk to the global spares, its memory beyond the first slot handed
   back to the system (the head stays, it links the spares) */
MXY_FN void mxy_chunk_spare(mxy_chunk *c) {
    int k = 0;
    while ((MXY_GATE_SLOT << k) < c->size) k++;
    if (c->size > MXY_GATE_SLOT) mxy_gate_discard((char *)c + MXY_GATE_SLOT, c->size - MXY_GATE_SLOT);
    mxy_gate_lock();
    c->next = mxy_gate_spare[k];
    mxy_gate_spare[k] = c;
    mxy_gate_unlock();
}

#if MXY_DEBUG
/* closed chunks kept inaccessible, oldest first; their slots point at the
   gate's record until they are reused */
typedef struct {
    mxy_chunk *c;
    size_t size;
    mxy_gate *ghost;
} mxy_gate_grave;

static mxy_gate_grave *mxy_gate_graves __attribute__((unused));
static size_t mxy_gate_ngraves __attribute__((unused)), mxy_gate_capgraves __attribute__((unused)),
    mxy_gate_oldest __attribute__((unused)), mxy_gate_buried __attribute__((unused));

/* the gate's chunks become inaccessible and point at a record of it */
MXY_FN void mxy_gate_bury(mxy_gate *g) {
    if (!g->chunks) return;
    mxy_gate *ghost = (mxy_gate *)mxy_alloc(sizeof(mxy_gate));
    memset(ghost, 0, sizeof *ghost);
    ghost->depth = -1;
    ghost->loc = g->loc;
    mxy_gate_lock();
    for (mxy_chunk *c = g->chunks, *next; c; c = next) {
        next = c->next;
        size_t size = c->size;
        mxy_gate_claim(c, ghost);
        memset((char *)c + sizeof(mxy_chunk), 0xdb, size - sizeof(mxy_chunk));
        mxy_gate_protect(c, size, 1);
        if (mxy_gate_oldest && mxy_gate_oldest == mxy_gate_ngraves) mxy_gate_oldest = mxy_gate_ngraves = 0;
        if (mxy_gate_ngraves == mxy_gate_capgraves) {
            if (mxy_gate_oldest) {
                memmove(mxy_gate_graves, mxy_gate_graves + mxy_gate_oldest, (mxy_gate_ngraves - mxy_gate_oldest) * sizeof(mxy_gate_grave));
                mxy_gate_ngraves -= mxy_gate_oldest;
                mxy_gate_oldest = 0;
            } else {
                mxy_gate_capgraves = mxy_gate_capgraves ? mxy_gate_capgraves * 2 : 256;
                mxy_gate_graves = (mxy_gate_grave *)mxy_realloc(mxy_gate_graves, mxy_gate_capgraves * sizeof(mxy_gate_grave));
            }
        }
        mxy_gate_graves[mxy_gate_ngraves++] = (mxy_gate_grave){c, size, ghost};
        mxy_gate_buried += size;
        ghost->pieces++;
    }
    mxy_gate_unlock();
    /* the oldest go back to the spares (mxy_chunk_spare takes the lock itself) */
    for (;;) {
        mxy_gate_lock();
        int over = mxy_gate_buried > MXY_GATE_KEEP && mxy_gate_oldest < mxy_gate_ngraves;
        mxy_gate_grave gr = over ? mxy_gate_graves[mxy_gate_oldest] : (mxy_gate_grave){0};
        if (over) {
            mxy_gate_oldest++;
            mxy_gate_buried -= gr.size;
        }
        mxy_gate_unlock();
        if (!over) break;
        mxy_gate_protect(gr.c, gr.size, 0);
        gr.c->size = gr.size;
        size_t first = ((uintptr_t)gr.c - mxy_gate_lo) >> MXY_GATE_SLOT_BITS;
        for (size_t i = 0; i < (gr.size >> MXY_GATE_SLOT_BITS); i++) mxy_gate_slots[first + i] = NULL;
        mxy_gate_lock();
        int last = --gr.ghost->pieces == 0;
        mxy_gate_unlock();
        if (last) free(gr.ghost);
        mxy_chunk_spare(gr.c);
    }
}

/* the location of the closed gate whose memory `addr` is in, for the fault report */
MXY_FN const char *mxy_gate_fault(uintptr_t addr) {
    uintptr_t off = addr - mxy_gate_lo;
    if (off >= mxy_gate_len) return NULL;
    mxy_gate *g = mxy_gate_slots[off >> MXY_GATE_SLOT_BITS];
    return g && g->depth < 0 ? (g->loc ? g->loc : "?") : NULL;
}
#else
MXY_FN const char *mxy_gate_fault(uintptr_t addr) {
    (void)addr;
    return NULL;
}
#endif

/* the next n bytes of g (n a multiple of 16) from a new chunk; NULL without one */
MXY_FN void *mxy_gate_grow(mxy_gate *g, size_t n) {
    size_t want = g->chunks ? g->chunks->size * 2 : MXY_GATE_SLOT;
    if (want > MXY_GATE_BIG) want = MXY_GATE_BIG;
    if (want < n + sizeof(mxy_chunk)) want = n + sizeof(mxy_chunk);
    mxy_chunk *c = mxy_chunk_get(want);
    if (!c) return NULL;
    mxy_gate_claim(c, g);
    c->next = g->chunks;
    g->chunks = c;
    char *p = (char *)c + sizeof(mxy_chunk);
    g->top = p + n;
    g->end = (char *)c + c->size;
    return p;
}

MXY_INLINE void *mxy_gate_bump(mxy_gate *g, size_t n) {
    n = (n + 15) & ~(size_t)15;
    char *p = g->top;
    if (__builtin_expect((size_t)(g->end - p) < n, 0)) return mxy_gate_grow(g, n);
    g->top = p + n;
    return p;
}

/* a block from mxy_valloc keeps its size 16 bytes before it, for realloc and
   the room check of string appends; mxy_vzalloc (objects, never resized) doesn't */
MXY_INLINE size_t mxy_gate_size(const void *p) { return *(const size_t *)((const char *)p - 16); }

MXY_FN void mxy_gate_adopted(void);

/* the span is used up: a heap block among the gate's values */
__attribute__((noinline, cold)) static void *mxy_gate_heap(mxy_gate *g, size_t n, int zero) {
    if (g) mxy_gate_adopted();
    return zero ? mxy_zalloc(n) : mxy_alloc(n);
}

/* outside every gate these are malloc and calloc, first and without the
   detour through mxy_gate_heap: most programs that use gates allocate most of
   their values outside them */
MXY_FN void *mxy_valloc(size_t n) {
    mxy_gate *g = mxy_gate_target;
    if (!g) return mxy_alloc(n);
    char *p = (char *)mxy_gate_bump(g, n + 16);
    if (__builtin_expect(!p, 0)) return mxy_gate_heap(g, n, 0);
    *(size_t *)p = n;
    return p + 16;
}

MXY_FN void *mxy_vzalloc(size_t n) {
    mxy_gate *g = mxy_gate_target;
    if (!g) return mxy_zalloc(n);
    void *p = mxy_gate_bump(g, n ? n : 1);
    if (__builtin_expect(!p, 0)) return mxy_gate_heap(g, n, 1);
    return memset(p, 0, n);
}

/* a block keeps its gate when it grows: in place when it is the newest */
MXY_FN void *mxy_vrealloc(void *p, size_t n) {
    if (!p) return mxy_valloc(n);
    mxy_gate *g = mxy_gate_of(p);
    if (!g) return mxy_realloc(p, n);
    char *h = (char *)p - 16;
    size_t old = mxy_gate_size(p);
    if (n <= old) return p;
    if (h + ((old + 16 + 15) & ~(size_t)15) == g->top && (size_t)(g->end - h) >= ((n + 16 + 15) & ~(size_t)15)) {
        g->top = h + ((n + 16 + 15) & ~(size_t)15);
        *(size_t *)h = n;
        return p;
    }
    mxy_gate *was = mxy_gate_to(g);
    void *q = mxy_valloc(n);
    mxy_gate_back(was);
    memcpy(q, p, old);
    return q;
}

MXY_INLINE void mxy_vfree(void *p) {
    if (mxy_gate_in_span(p)) {
#if MXY_DEBUG
        (void)mxy_gate_of(p);
#endif
        return;
    }
    free(p);
}

/* the gate may hold something older from now on: the drops it put off run */
MXY_FN void mxy_gate_flip(mxy_gate *g) {
    g->dirty = 1;
    __atomic_fetch_sub(&mxy_gates_clean, 1, __ATOMIC_RELAXED);
    mxy_dropjob *jobs = g->skipped;
    int64_t n = g->nskipped;
    g->skipped = NULL;
    g->nskipped = g->capskipped = 0;
    for (int64_t i = 0; i < n; i++) mxy_drop_deep(jobs[i].p, jobs[i].fn);
    free(jobs);
}

/* a retain of p while the allocation target is a clean gate */
MXY_FN void mxy_gate_saw(const void *p) {
    mxy_gate *t = mxy_gate_target;
    if (t && !t->dirty && mxy_gate_depth(mxy_gate_of(p)) < t->depth) mxy_gate_flip(t);
}

/* something older reaches the code running in the allocation target */
MXY_FN void mxy_gate_adopted(void) {
    mxy_gate *t = mxy_gate_target;
    if (t && !t->dirty) mxy_gate_flip(t);
}

/* a pointer generated code got from somewhere older: as mxy_gate_saw */
MXY_INLINE void *mxy_gate_seen(void *p) {
    MXY_GATE_SEE(p, !p);
    return p;
}

/* p (not NULL, not immortal) may be stored where `to` lives: it is at least as
   old. One strictly older makes `to` hold something older */
MXY_INLINE int mxy_gate_holds(const void *p, mxy_gate *to) {
    int d = mxy_gate_depth(mxy_gate_of(p)), td = mxy_gate_depth(to);
    if (d > td) return 0;
    if (__builtin_expect(d < td && !to->dirty, 0)) mxy_gate_flip(to);
    return 1;
}

/* the drop of p, in a clean gate, put off. The log is drained (and refilled by
   what that drops) at a million entries, which bounds it and the counts it
   leaves too high */
MXY_FN int mxy_gate_put_off(mxy_gate *g, void *p, void (*fn)(void *)) {
    if (g->nskipped == g->capskipped) {
        if (g->capskipped >= ((int64_t)1 << 20)) {
            mxy_dropjob *jobs = g->skipped;
            int64_t n = g->nskipped;
            g->skipped = NULL;
            g->nskipped = g->capskipped = 0;
            for (int64_t i = 0; i < n; i++) jobs[i].fn(jobs[i].p);
            free(jobs);
        }
        if (g->nskipped == g->capskipped) {
            g->capskipped = g->capskipped ? g->capskipped * 2 : 256;
            g->skipped = (mxy_dropjob *)mxy_realloc(g->skipped, (size_t)g->capskipped * sizeof(mxy_dropjob));
        }
    }
    g->skipped[g->nskipped++] = (mxy_dropjob){p, fn};
    return 1;
}

MXY_INLINE int mxy_gate_skip(void *p, void (*fn)(void *)) {
    if (!mxy_gate_in_span(p)) return 0;
    mxy_gate *g = mxy_gate_of(p);
    return g && !g->dirty && mxy_gate_put_off(g, p, fn);
}

#ifdef MXY_CYCLES
MXY_FN void mxy_cyc_gate(mxy_gate *g);
#endif

MXY_FN void mxy_gate_open(mxy_gate *g, const char *loc) {
    g->top = g->end = NULL;
#ifdef MXY_CYCLES
    g->cycroots = NULL;
#endif
    g->chunks = NULL;
    g->prev = mxy_gate_target;
    g->up = mxy_gate_top;
    g->depth = g->up ? g->up->depth + 1 : 1;
    g->pieces = 0;
    g->arena = 0;
    g->loc = loc;
    g->skipped = NULL;
    g->nskipped = g->capskipped = 0;
#ifdef MXY_GATE_NOSKIP
    g->dirty = 1;
#else
    g->dirty = 0;
    __atomic_fetch_add(&mxy_gates_clean, 1, __ATOMIC_RELAXED);
#endif
    mxy_gate_top = mxy_gate_target = g;
}

/* the memory of g goes: kept inaccessible for a while in debug builds, to this
   thread's cache or the spares otherwise */
MXY_FN void mxy_gate_free_chunks(mxy_gate *g) {
#if MXY_DEBUG
    mxy_gate_bury(g);
#else
    for (mxy_chunk *c = g->chunks, *next; c; c = next) {
        next = c->next;
        mxy_gate_claim(c, NULL);
        if (mxy_gate_cached + c->size <= MXY_GATE_CACHE) {
            c->next = mxy_gate_cache;
            mxy_gate_cache = c;
            mxy_gate_cached += c->size;
        } else {
            mxy_chunk_spare(c);
        }
    }
#endif
    g->chunks = NULL;
    g->top = g->end = NULL;
}

MXY_FN void mxy_gate_close(mxy_gate *g) {
    if (mxy_gate_top != g) mxy_panic(g->loc, "gates closed out of order");
    if (!g->dirty) {
#if MXY_DEBUG
        mxy_gate_flip(g); /* the drops run after all, so the leak report sees every object go */
#else
        free(g->skipped);
        g->skipped = NULL;
        __atomic_fetch_sub(&mxy_gates_clean, 1, __ATOMIC_RELAXED);
#endif
    }
#ifdef MXY_CYCLES
    mxy_cyc_gate(g);
#endif
    mxy_gate_free_chunks(g);
    mxy_gate_top = g->up;
    mxy_gate_target = g->prev;
}

/* Arenas as values (std/arena.mxy): a gate whose memory outlives its block.
   `gate (a) { ... }` makes `a` the allocation target, as a gate block does,
   with the same copy-outs; its closing brace leaves the memory alone, and
   a.reset() or a.free() (or the last reference going) gives it back. While no
   block of it is open its depth is MXY_ARENA_SHUT, younger than any open
   gate, so a value of it found anywhere is copied out, never stored. Its drops
   always run (it is never clean): a log of put-off drops would have to wait
   for the reset. */
#define MXY_ARENA_SHUT (1 << 30)

typedef struct mxy_arena {
    mxy_gate g;
    int open;  /* a block of it is open (on some thread) */
    int freed; /* free() was called: any use panics */
} mxy_arena;

MXY_FN void *mxy_arena_new(void) {
    mxy_arena *a = (mxy_arena *)mxy_zalloc(sizeof(mxy_arena));
    a->g.depth = MXY_ARENA_SHUT;
    a->g.dirty = 1;
    a->g.arena = 1;
    return a;
}

MXY_FN void mxy_arena_check(mxy_arena *a, const char *loc, const char *what) {
    if (a->freed) mxy_panic(loc, "%s an arena after its free()", what);
    if (__atomic_load_n(&a->open, __ATOMIC_ACQUIRE)) mxy_panic(loc, "%s an arena inside a `gate (...)` block of it", what);
}

MXY_FN mxy_gate *mxy_arena_enter(void *p, const char *loc) {
    mxy_arena *a = (mxy_arena *)p;
    if (a->freed) mxy_panic(loc, "entered an arena after its free()");
    if (__atomic_exchange_n(&a->open, 1, __ATOMIC_ACQ_REL)) mxy_panic(loc, "entered an arena that a `gate (...)` block already has open");
    mxy_gate *g = &a->g;
    g->prev = mxy_gate_target;
    g->up = mxy_gate_top;
    g->depth = g->up ? g->up->depth + 1 : 1;
    g->loc = loc;
#ifdef MXY_CYCLES
    g->cycroots = NULL;
#endif
    mxy_gate_top = mxy_gate_target = g;
    return g;
}

MXY_FN void mxy_arena_leave(mxy_gate *g) {
    if (mxy_gate_top != g) mxy_panic(g->loc, "gates closed out of order");
#ifdef MXY_CYCLES
    mxy_cyc_gate(g); /* nothing outside can reach what the block made */
#endif
    mxy_gate_top = g->up;
    mxy_gate_target = g->prev;
    g->depth = MXY_ARENA_SHUT;
    __atomic_store_n(&((mxy_arena *)g)->open, 0, __ATOMIC_RELEASE);
}

MXY_FN void mxy_arena_reset(void *p, const char *loc) {
    mxy_arena *a = (mxy_arena *)p;
    mxy_arena_check(a, loc, "reset");
    mxy_gate_free_chunks(&a->g);
}

MXY_FN void mxy_arena_free(void *p, const char *loc) {
    mxy_arena *a = (mxy_arena *)p;
    mxy_arena_check(a, loc, "freed");
    mxy_gate_free_chunks(&a->g);
    a->freed = 1;
}

/* the last reference to the Arena went */
MXY_FN void mxy_arena_drop(void *p) {
    mxy_arena *a = (mxy_arena *)p;
    if (!a) return;
    if (!a->freed) mxy_gate_free_chunks(&a->g);
    free(a);
}

/* a task that waits gives its thread to other tasks: they start with no gate
   open, and the task finds its own again when it resumes */
typedef struct {
    mxy_gate *top;
    mxy_gate *target;
} mxy_gate_state;

MXY_INLINE mxy_gate_state mxy_gate_leave(void) {
    mxy_gate_state s = {mxy_gate_top, mxy_gate_target};
    mxy_gate_top = mxy_gate_target = NULL;
    return s;
}

MXY_INLINE void mxy_gate_resume(mxy_gate_state s) {
    mxy_gate_top = s.top;
    mxy_gate_target = s.target;
}
#else
/* std/arena.mxy without a gate block anywhere: an arena is never entered, so
   it never holds memory */
MXY_FN void *mxy_arena_new(void) { return mxy_zalloc(sizeof(int)); }
MXY_FN void mxy_arena_reset(void *p, const char *loc) {
    if (*(int *)p) mxy_panic(loc, "reset an arena after its free()");
}
MXY_FN void mxy_arena_free(void *p, const char *loc) {
    if (*(int *)p) mxy_panic(loc, "freed an arena after its free()");
    *(int *)p = 1;
}
MXY_FN void mxy_arena_drop(void *p) { free(p); }
#endif
