/* moxy runtime: the cycle collector (--cycles only; appended to the runtime when
   the program is built with it, and absent otherwise)

   Synchronous trial deletion (Bacon and Rajan, "Concurrent Cycle Collection in
   Reference Counted Systems", 2001, the synchronous part), over ref structs only.

   Which objects take part. The compiler sets `cyc` on the descriptor of every
   type that can be part of a cycle (a type that can reach itself through strong
   fields, or holds a closure or a dyn value, which can hold anything). Objects of
   those types carry one more word after their fields (and after the allocation
   site, in debug builds): their colour and whether they are buffered. The 16-byte
   header doesn't change. Shared objects (MXY_OBJ_SHARED) never take part: another
   thread could change their counts while a collection looks at them. They count
   as references from outside, so whatever they hold stays alive.

   Possible roots. When a release leaves a candidate with strong references, the
   object may now be held only by a cycle, so it goes in this thread's buffer
   (once; the buffer holds a weak reference so the memory outlives a normal free
   meanwhile). A collection runs when a ref struct is allocated with the buffer
   at its limit, and once when main returns (before the leak report). Never
   inside a release: code between a release and the store that follows it can
   leave a field naming an object it no longer counts.

   Children. An object's children are found with the type's `share` helper, run
   with mxy_cyc_visit set: values are looked into instead of marked (core.h), ref
   structs behind strong fields are passed to the collector, weak and unowned
   fields are skipped. A list, map, closure or dyn value is looked into only when
   the object holds it alone (its count is 1); a value held twice could be held
   from outside the cycle, so what's in it counts as reached from outside. A
   root whose walk met such a value stays in the buffer if it survives, so the
   cycle is found once the other holder lets go.

   Gates. Nothing older can hold a gate value (escapes are copied out), so no
   heap cycle runs through a gate object, and a gate object is never one of
   the thread's roots and is never walked by its collections: one that holds a
   heap object counts as a reference from outside, which keeps it alive. A
   gate object that may be held only by a cycle goes in its gate's own buffer
   instead, and when the gate closes those roots are collected with only that
   gate's objects walked, so the Drops of cycles made in the gate run and what
   they hold from outside is released. A gate that held nothing older when it
   closes in a release build skips that: its drops are skipped too and the
   memory goes with the gate. Garbage in a gate is never given to free().

   A collection: (1) mark gray: from each root still purple, subtract every
   internal reference from the counts of what it reaches. (2) scan: whatever is
   left with references is reached from outside; it and everything it reaches is
   black again, with its counts restored. (3) what stays white is garbage.

   Freeing garbage, in order:
     1. each garbage object is held (one strong reference) and its internal
        references are counted again, so nothing in it is freed early;
     2. weak references to garbage read as null from here on;
     3. every Drop in the garbage runs, with all fields intact, in the order the
        collector found them; strong and unowned fields to other garbage can
        still be read;
     4. every field of every garbage object is released (what only the garbage
        held is freed now, its Drops running; an unowned read of garbage from
        one of those panics in debug builds);
     5. each object must be down to the collector's hold: a Drop that stored a
        reference to garbage somewhere is a panic. The memory is freed, or kept
        as a tombstone while weak references remain. */

typedef struct mxy_cyc {
    void (*fields)(void *self); /* releases what the fields hold */
    void (*drop)(void *self);   /* the type's Drop, or NULL */
} mxy_cyc;

#define MXY_CYC_BLACK 0u
#define MXY_CYC_GRAY 1u
#define MXY_CYC_WHITE 2u
#define MXY_CYC_PURPLE 3u
#define MXY_CYC_COLOR 3u
#define MXY_CYC_BUFFERED 4u
#define MXY_CYC_DEAD 8u /* garbage being freed */

/* buffered roots before a collection; raised to the number of live objects the
   last one walked, so a large live graph isn't walked again for a few roots */
#define MXY_CYC_MIN 10000

typedef struct {
    mxy_obj **items;
    int64_t len;
    int64_t cap;
} mxy_cycvec;

enum { MXY_CYC_MARK, MXY_CYC_SCAN, MXY_CYC_SCANBLACK, MXY_CYC_WHITEN, MXY_CYC_RESTORE };

typedef struct {
    mxy_cycvec roots;   /* possible roots, each holding a weak reference */
    mxy_cycvec stack;   /* work for mark, scan and collect */
    mxy_cycvec blacks;  /* work for scanblack */
    mxy_cycvec garbage;
    int64_t limit;
    int64_t walked;
    int phase;
    int busy;
    int releasing; /* the garbage's fields are being released */
#ifdef MXY_GATES
    mxy_gate *scope; /* the gate being collected; NULL: the heap */
#endif
} mxy_cycs;

static MXY_TLS mxy_cycs mxy_cycling __attribute__((unused));

MXY_FN size_t mxy_cyc_at(const mxy_type *t) { return mxy_obj_site_at(t) + (t->track ? sizeof(mxy_site *) : 0); }
MXY_FN size_t mxy_cyc_size(const mxy_type *t) { return mxy_cyc_at(t) + sizeof(uintptr_t); }
MXY_INLINE uintptr_t *mxy_cyc_state(mxy_obj *o) { return (uintptr_t *)((char *)o + mxy_cyc_at(o->type)); }
MXY_INLINE unsigned mxy_cyc_color(mxy_obj *o) { return (unsigned)(*mxy_cyc_state(o) & MXY_CYC_COLOR); }
MXY_INLINE void mxy_cyc_paint(mxy_obj *o, unsigned c) {
    uintptr_t *s = mxy_cyc_state(o);
    *s = (*s & ~(uintptr_t)MXY_CYC_COLOR) | c;
}

/* garbage: weak references read as null */
MXY_FN int mxy_cyc_dead(mxy_obj *o) { return o->type->cyc && (*mxy_cyc_state(o) & MXY_CYC_DEAD); }

/* garbage whose fields are going: an unowned read is a use after free */
MXY_FN int mxy_cyc_gone(mxy_obj *o) { return mxy_cycling.releasing && mxy_cyc_dead(o); }

MXY_FN void mxy_cyc_push(mxy_cycvec *v, mxy_obj *o) {
    if (v->len == v->cap) {
        v->cap = v->cap ? v->cap * 2 : 256;
        v->items = (mxy_obj **)mxy_realloc(v->items, (size_t)v->cap * sizeof(mxy_obj *));
    }
    v->items[v->len++] = o;
}

MXY_INLINE uint64_t mxy_cyc_strong(mxy_obj *o) { return o->count & MXY_OBJ_STRONG_MASK; }

/* one strong child of the object being walked, per phase */
MXY_FN void mxy_cyc_child(void *p) {
    mxy_obj *o = (mxy_obj *)p;
    uint64_t c = __atomic_load_n(&o->count, __ATOMIC_RELAXED);
    if (!MXY_OBJ_PLAIN(c) || !o->type->cyc) return;
    mxy_cycs *g = &mxy_cycling;
#ifdef MXY_GATES
    if (mxy_gate_in_span(o) ? mxy_gate_of(o) != g->scope : g->scope != NULL) return; /* outside what is collected */
#endif
    switch (g->phase) {
    case MXY_CYC_MARK:
        if (!(c & MXY_OBJ_STRONG_MASK)) mxy_panic(NULL, "cycle collector: %s has fewer references than fields naming it", o->type->name);
        o->count = c - MXY_OBJ_STRONG;
        if (mxy_cyc_color(o) != MXY_CYC_GRAY) {
            mxy_cyc_paint(o, MXY_CYC_GRAY);
            mxy_cyc_push(&g->stack, o);
            g->walked++;
        }
        break;
    case MXY_CYC_SCAN:
        mxy_cyc_push(&g->stack, o);
        break;
    case MXY_CYC_SCANBLACK:
        o->count = c + MXY_OBJ_STRONG;
        if (mxy_cyc_color(o) != MXY_CYC_BLACK) {
            mxy_cyc_paint(o, MXY_CYC_BLACK);
            mxy_cyc_push(&g->blacks, o);
        }
        break;
    case MXY_CYC_WHITEN:
        if (mxy_cyc_color(o) == MXY_CYC_WHITE) {
            *mxy_cyc_state(o) = MXY_CYC_BLACK | MXY_CYC_DEAD;
            mxy_cyc_push(&g->stack, o);
            mxy_cyc_push(&g->garbage, o);
        }
        break;
    default:
        o->count = c + MXY_OBJ_STRONG;
        break;
    }
}

MXY_FN void mxy_cyc_walk(mxy_obj *o, int phase) {
    mxy_cycling.phase = phase;
    if (!o->type->share) return;
    mxy_cyc_visit = mxy_cyc_child;
    o->type->share(o);
    mxy_cyc_visit = NULL;
}

MXY_FN void mxy_cyc_drain(mxy_cycvec *v, int phase) {
    while (v->len) mxy_cyc_walk(v->items[--v->len], phase);
}

MXY_FN void mxy_cyc_mark(mxy_obj *s) {
    mxy_cycs *g = &mxy_cycling;
    if (mxy_cyc_color(s) == MXY_CYC_GRAY) return;
    mxy_cyc_paint(s, MXY_CYC_GRAY);
    g->walked++;
    mxy_cyc_push(&g->stack, s);
    mxy_cyc_drain(&g->stack, MXY_CYC_MARK);
}

MXY_FN void mxy_cyc_scanblack(mxy_obj *s) {
    mxy_cycs *g = &mxy_cycling;
    mxy_cyc_paint(s, MXY_CYC_BLACK);
    mxy_cyc_push(&g->blacks, s);
    mxy_cyc_drain(&g->blacks, MXY_CYC_SCANBLACK);
}

MXY_FN void mxy_cyc_scan(mxy_obj *s) {
    mxy_cycs *g = &mxy_cycling;
    mxy_cyc_push(&g->stack, s);
    while (g->stack.len) {
        mxy_obj *o = g->stack.items[--g->stack.len];
        if (mxy_cyc_color(o) != MXY_CYC_GRAY) continue;
        if (mxy_cyc_strong(o)) {
            mxy_cyc_scanblack(o);
        } else {
            mxy_cyc_paint(o, MXY_CYC_WHITE);
            mxy_cyc_walk(o, MXY_CYC_SCAN);
        }
    }
}

MXY_FN void mxy_cyc_whiten(mxy_obj *s) {
    mxy_cycs *g = &mxy_cycling;
    if (mxy_cyc_color(s) != MXY_CYC_WHITE) return;
    *mxy_cyc_state(s) = MXY_CYC_BLACK | MXY_CYC_DEAD;
    mxy_cyc_push(&g->garbage, s);
    mxy_cyc_push(&g->stack, s);
    mxy_cyc_drain(&g->stack, MXY_CYC_WHITEN);
}

/* the garbage, freed in the order the header describes */
MXY_FN void mxy_cyc_free(mxy_cycvec *gb) {
    int64_t n = gb->len;
    for (int64_t i = 0; i < n; i++) gb->items[i]->count += MXY_OBJ_STRONG;
    for (int64_t i = 0; i < n; i++) mxy_cyc_walk(gb->items[i], MXY_CYC_RESTORE);
    for (int64_t i = 0; i < n; i++) {
        mxy_obj *o = gb->items[i];
        if (o->type->cyc->drop) o->type->cyc->drop(o);
    }
    mxy_cycling.releasing = 1;
    for (int64_t i = 0; i < n; i++) {
        mxy_obj *o = gb->items[i];
        o->type->cyc->fields(o);
    }
    mxy_cycling.releasing = 0;
    for (int64_t i = 0; i < n; i++) {
        mxy_obj *o = gb->items[i];
        uint64_t c = __atomic_load_n(&o->count, __ATOMIC_ACQUIRE);
        if (!MXY_OBJ_PLAIN(c) || (c & MXY_OBJ_STRONG_MASK) != MXY_OBJ_STRONG)
            mxy_panic(mxy_here, "a Drop kept a reference to a %s that the cycle collector is freeing", o->type->name);
#if MXY_DEBUG
        if (o->type->track) mxy_site_died(*mxy_obj_site(o->type, o));
#endif
        o->count = c -= MXY_OBJ_STRONG;
        if (c == MXY_OBJ_WEAK) mxy_vfree(o);
        else mxy_obj_weak_release(o);
    }
}

/* collects `roots` (taken over); survivors that may still be in a cycle go
   back to `again`, or are let go when it is NULL. The number of objects freed */
MXY_FN int64_t mxy_cyc_run(mxy_cycvec roots, mxy_cycvec *again) {
    mxy_cycs *g = &mxy_cycling;
    g->walked = 0;
    /* 1) from each root still purple; the rest leave the buffer. `held` marks
       the roots whose walk met a value held from outside too */
    int64_t n = 0;
    char *held = (char *)mxy_zalloc((size_t)roots.len);
    for (int64_t i = 0; i < roots.len; i++) {
        mxy_obj *o = roots.items[i];
        uint64_t c = __atomic_load_n(&o->count, __ATOMIC_RELAXED);
        if (MXY_OBJ_PLAIN(c) && (c & MXY_OBJ_STRONG_MASK) && mxy_cyc_color(o) == MXY_CYC_PURPLE) {
            mxy_cyc_held = 0;
            mxy_cyc_mark(o);
            held[n] = (char)mxy_cyc_held;
            roots.items[n++] = o;
            continue;
        }
        /* a root shared since keeps its mark: another thread may read the word now */
        if (MXY_OBJ_PLAIN(c)) *mxy_cyc_state(o) &= ~(uintptr_t)MXY_CYC_BUFFERED;
        mxy_obj_weak_release(o);
    }
    /* 2) */
    for (int64_t i = 0; i < n; i++) mxy_cyc_scan(roots.items[i]);
    /* 3) */
    for (int64_t i = 0; i < n; i++) *mxy_cyc_state(roots.items[i]) &= ~(uintptr_t)MXY_CYC_BUFFERED;
    for (int64_t i = 0; i < n; i++) mxy_cyc_whiten(roots.items[i]);
    mxy_cycvec gb = g->garbage;
    memset(&g->garbage, 0, sizeof g->garbage);
    int64_t live = g->walked - gb.len, freed = gb.len;
    mxy_cyc_free(&gb);
    for (int64_t i = 0; i < n; i++) {
        mxy_obj *o = roots.items[i];
        if (again && held[i] && MXY_OBJ_PLAIN(__atomic_load_n(&o->count, __ATOMIC_RELAXED)) &&
            !(*mxy_cyc_state(o) & (MXY_CYC_DEAD | MXY_CYC_BUFFERED))) {
            /* buffered again with the weak reference it has */
            *mxy_cyc_state(o) = MXY_CYC_BUFFERED | MXY_CYC_PURPLE;
            mxy_cyc_push(again, o);
        } else {
            mxy_obj_weak_release(o);
        }
    }
    free(held);
    free(roots.items);
    free(gb.items);
    if (again) g->limit = live > MXY_CYC_MIN ? live : MXY_CYC_MIN;
    return freed;
}

MXY_FN int64_t mxy_cyc_collect(void) {
    mxy_cycs *g = &mxy_cycling;
    if (g->busy || !g->roots.len) return 0;
    g->busy = 1;
    mxy_cycvec roots = g->roots;
    memset(&g->roots, 0, sizeof g->roots);
    int64_t n = mxy_cyc_run(roots, &g->roots);
    g->busy = 0;
    return n;
}

#ifdef MXY_GATES
/* the gate is closing: its own roots. While it held nothing older (release
   builds), all its cycles hold is its memory */
MXY_FN void mxy_cyc_gate(mxy_gate *gt) {
    mxy_cycvec *v = (mxy_cycvec *)gt->cycroots;
    if (!v) return;
    gt->cycroots = NULL;
    mxy_cycs *g = &mxy_cycling;
    if (!gt->dirty) {
        free(v->items);
        free(v);
        return;
    }
    /* a Drop run by a heap collection can close a gate: what that collection is
       in the middle of stays as it was */
    int busy = g->busy, releasing = g->releasing, phase = g->phase;
    mxy_gate *scope = g->scope;
    int64_t walked = g->walked;
    g->releasing = 0;
    g->busy = 1;
    g->scope = gt;
    /* a Drop that runs here may release more of the gate's objects into a new buffer */
    while (v) {
        mxy_cyc_run(*v, NULL);
        free(v);
        v = (mxy_cycvec *)gt->cycroots;
        gt->cycroots = NULL;
    }
    g->scope = scope;
    g->walked = walked;
    g->phase = phase;
    g->releasing = releasing;
    g->busy = busy;
}
#endif

/* a release left o with strong references: it may be held only by a cycle now */
MXY_FN void mxy_cyc_kept(mxy_obj *o) {
    uintptr_t *s = mxy_cyc_state(o);
    if (*s & MXY_CYC_DEAD) return;
    if (*s & MXY_CYC_BUFFERED) {
        *s = MXY_CYC_BUFFERED | MXY_CYC_PURPLE;
        return;
    }
    *s = MXY_CYC_BUFFERED | MXY_CYC_PURPLE;
    o->count += MXY_OBJ_WEAK;
#ifdef MXY_GATES
    if (mxy_gate_in_span(o)) {
        mxy_gate *gt = mxy_gate_of(o);
        if (!gt->cycroots) gt->cycroots = mxy_zalloc(sizeof(mxy_cycvec));
        mxy_cyc_push((mxy_cycvec *)gt->cycroots, o);
        return;
    }
#endif
    mxy_cyc_push(&mxy_cycling.roots, o);
}

/* before each ref struct allocation */
MXY_FN void mxy_cyc_tick(void) {
    mxy_cycs *g = &mxy_cycling;
    if (g->roots.len >= (g->limit ? g->limit : MXY_CYC_MIN)) mxy_cyc_collect();
}

/* until nothing more is freed (a Drop can let go of the last outside reference
   to another cycle): when main returns, and for std/cycles collect() */
MXY_FN long long mxy_cycles_collect(void) {
    long long all = 0, n;
    while ((n = mxy_cyc_collect())) all += n;
    return all;
}

MXY_FN bool mxy_cycles_enabled(void) { return true; }

MXY_FN void mxy_cyc_exit(void) { mxy_cycles_collect(); }

/* weak and unowned fields, from a type's share helper: shared like the rest, but
   not references the collector may count */
MXY_FN void mxy_obj_share_weak(void *p) {
    if (!mxy_cyc_visit) mxy_obj_share(p);
}
