/* moxy runtime: ref objects (shared, reference counted, with weak references)

   Every object starts with a 16-byte header: one count word and a pointer to
   its type's static descriptor. The count word holds

     bits  0-30  strong references
     bit  31     MXY_OBJ_SHARED: another thread can reach the object, so its
                 counts change with atomics. Without it they are plain loads
                 and stores (core.h has the same scheme for the other values)
     bits 32-62  weak references, plus one held collectively by all strong ones
     bit  63     MXY_OBJ_IMMORTAL: counts never change, the object is never freed

   Fields are dropped when the last strong reference goes; memory is freed when
   the last weak one goes.

   A type's `track` is set when the file that made its objects was a debug
   build: each object then carries its allocation site (leak.h) after its
   fields, and debug code that frees an object checks it. Release code never
   looks (the check costs 10% on binary-trees), so a debug object freed by
   release code in another translation unit is reported as a leak.

   `share` marks what the fields hold shared (generated only in programs that
   start threads, and under --cycles, whose collector walks fields with it),
   and `sendable` is set for a `shared ref struct`: only those may cross into
   another thread. With --cycles, `cyc` is set for the types that can be part
   of a cycle (cycle.h). */
typedef struct mxy_type {
    void (*drop)(void *self);
    void (*fmt)(mxy_buf *b, const void *self);
    const char *name;
    size_t size;
    int track;
    void (*share)(void *self);
    int sendable;
#ifdef MXY_CYCLES
    const struct mxy_cyc *cyc;
#endif
} mxy_type;

typedef struct mxy_obj {
    uint64_t count;
    const mxy_type *type;
} mxy_obj;

#define MXY_OBJ_STRONG 1ull
#define MXY_OBJ_STRONG_MASK 0x7fffffffull
#define MXY_OBJ_SHARED (1ull << 31)
#define MXY_OBJ_WEAK (1ull << 32)
#define MXY_OBJ_WEAK_MASK (0x7fffffffull << 32)
#define MXY_OBJ_IMMORTAL (1ull << 63)
#define MXY_OBJ_PLAIN(c) (!((c) & (MXY_OBJ_IMMORTAL | MXY_OBJ_SHARED)))

/* a tracked object keeps its allocation site just past its fields */
MXY_INLINE size_t mxy_obj_site_at(const mxy_type *t) { return (t->size + sizeof(void *) - 1) & ~(sizeof(void *) - 1); }
MXY_INLINE mxy_site **mxy_obj_site(const mxy_type *t, void *o) { return (mxy_site **)((char *)o + mxy_obj_site_at(t)); }

#ifdef MXY_CYCLES
MXY_FN size_t mxy_cyc_size(const mxy_type *t);
MXY_FN void mxy_cyc_tick(void);
MXY_FN void mxy_cyc_kept(mxy_obj *o);
MXY_FN int mxy_cyc_dead(mxy_obj *o);
MXY_FN int mxy_cyc_gone(mxy_obj *o);
#endif

MXY_FN void *mxy_obj_new(const mxy_type *t, mxy_site *site) {
    mxy_obj *o;
    /* a shared ref struct is made for other threads: never in a gate */
#ifdef MXY_CYCLES
    mxy_cyc_tick();
    if (t->cyc) {
        o = (mxy_obj *)(t->sendable ? mxy_zalloc(mxy_cyc_size(t)) : mxy_oalloc(mxy_cyc_size(t)));
    } else
#endif
    {
        size_t n = t->track ? mxy_obj_site_at(t) + sizeof(mxy_site *) : t->size;
        o = (mxy_obj *)(t->sendable ? mxy_zalloc(n) : mxy_oalloc(n));
    }
    if (t->track) {
        *mxy_obj_site(t, o) = site;
        mxy_site_born(site, t->name);
    } else {
        (void)site;
    }
    o->count = MXY_OBJ_STRONG | MXY_OBJ_WEAK;
    o->type = t;
    return o;
}

MXY_INLINE void mxy_obj_count_add(mxy_obj *o, uint64_t n) {
    uint64_t c = __atomic_load_n(&o->count, __ATOMIC_RELAXED);
    MXY_GATE_SEE(o, c & MXY_OBJ_IMMORTAL);
    if (__builtin_expect(MXY_OBJ_PLAIN(c), 1)) o->count = c + n;
    else if (!(c & MXY_OBJ_IMMORTAL)) __atomic_fetch_add(&o->count, n, __ATOMIC_RELAXED);
}

/* the count word after taking n away */
MXY_INLINE uint64_t mxy_obj_count_sub(mxy_obj *o, uint64_t c, uint64_t n) {
    if (__builtin_expect(MXY_OBJ_PLAIN(c), 1)) return o->count = c - n;
    return __atomic_sub_fetch(&o->count, n, __ATOMIC_ACQ_REL);
}

MXY_INLINE void *mxy_obj_retain(void *p) {
    if (p) mxy_obj_count_add((mxy_obj *)p, MXY_OBJ_STRONG);
    return p;
}

MXY_INLINE void *mxy_obj_weak_retain(void *p) {
    if (p) mxy_obj_count_add((mxy_obj *)p, MXY_OBJ_WEAK);
    return p;
}

MXY_FN void mxy_obj_weak_release(void *p) {
    mxy_obj *o = (mxy_obj *)p;
    if (!o) return;
    uint64_t c = __atomic_load_n(&o->count, __ATOMIC_RELAXED);
    if (c & MXY_OBJ_IMMORTAL) return;
    if (!(mxy_obj_count_sub(o, c, MXY_OBJ_WEAK) & MXY_OBJ_WEAK_MASK)) mxy_vfree(o);
}

/* the last strong reference is gone: drop the fields, then give up the weak
   reference all strong ones shared. With no other weak references nothing can
   reach the object any more, so it is freed without touching the count. */
MXY_FN void mxy_obj_finish(void *p) {
    mxy_obj *o = (mxy_obj *)p;
#if MXY_DEBUG
    if (o->type->track) mxy_site_died(*mxy_obj_site(o->type, o));
#endif
    if (o->type->drop) o->type->drop(o);
    if ((__atomic_load_n(&o->count, __ATOMIC_ACQUIRE) & ~MXY_OBJ_SHARED) == MXY_OBJ_WEAK) mxy_vfree(o);
    else mxy_obj_weak_release(o);
}

MXY_FN void mxy_obj_release_shared(mxy_obj *o, uint64_t c) {
    if (c & MXY_OBJ_IMMORTAL) return;
    if (__atomic_sub_fetch(&o->count, MXY_OBJ_STRONG, __ATOMIC_ACQ_REL) & MXY_OBJ_STRONG_MASK) return;
    mxy_drop_deep(o, mxy_obj_finish);
}

/* inline: an unshared release is a load, a store and two tests */
MXY_INLINE void mxy_obj_release(void *p) {
    mxy_obj *o = (mxy_obj *)p;
    if (!o) return;
    uint64_t c = __atomic_load_n(&o->count, __ATOMIC_RELAXED);
    if (__builtin_expect(!MXY_OBJ_PLAIN(c), 0)) {
        mxy_obj_release_shared(o, c);
        return;
    }
    o->count = c -= MXY_OBJ_STRONG;
    if (!(c & MXY_OBJ_STRONG_MASK)) mxy_drop_deep(o, mxy_obj_finish);
#ifdef MXY_CYCLES
    else if (o->type->cyc) mxy_cyc_kept(o);
#endif
}

/* `x = T{...}` (reuse in place): when the variable at `slot` holds the only
   reference to an object of type t, the object's fields are dropped and its memory
   is handed back zeroed for the new object, and the variable is left NULL.
   Otherwise NULL, and the caller allocates as usual. The count word must be
   exactly one strong reference plus the collective weak one: MXY_OBJ_SHARED
   (another thread can reach it, even with one reference left), immortality and
   outside weak references all make it differ */
MXY_FN void *mxy_obj_reuse(void *slot, const mxy_type *t, mxy_site *site) {
    mxy_obj *o;
    memcpy(&o, slot, sizeof o);
    if (!o || o->type != t || __atomic_load_n(&o->count, __ATOMIC_ACQUIRE) != (MXY_OBJ_STRONG | MXY_OBJ_WEAK)) return NULL;
    memset(slot, 0, sizeof o);
#if MXY_DEBUG
    if (t->track) {
        mxy_site_died(*mxy_obj_site(t, o));
        *mxy_obj_site(t, o) = site;
        mxy_site_born(site, t->name);
    }
#else
    (void)site;
#endif
    if (t->drop) t->drop(o);
    memset((char *)o + sizeof(mxy_obj), 0, t->size - sizeof(mxy_obj));
    return o;
}

/* strong reference from a weak one, or NULL once the object is gone */
MXY_FN void *mxy_obj_weak_load(void *p) {
    mxy_obj *o = (mxy_obj *)p;
    if (!o) return NULL;
    uint64_t c = __atomic_load_n(&o->count, __ATOMIC_ACQUIRE);
    if (c & MXY_OBJ_IMMORTAL) return o;
    if (MXY_OBJ_PLAIN(c)) {
        if (!(c & MXY_OBJ_STRONG_MASK)) return NULL;
#ifdef MXY_CYCLES
        if (mxy_cyc_dead(o)) return NULL;
#endif
        o->count = c + MXY_OBJ_STRONG;
        return o;
    }
    while (c & MXY_OBJ_STRONG_MASK)
        if (__atomic_compare_exchange_n(&o->count, &c, c + MXY_OBJ_STRONG, 1, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            return o;
    return NULL;
}

MXY_FN MXY_NORETURN void mxy_obj_unsendable(const mxy_obj *o) {
    mxy_panic(mxy_here, "a plain ref struct %s crossed into another thread (%s); declare it `shared ref struct %s`",
              o->type->name, mxy_share_why, o->type->name);
}

MXY_FN void mxy_obj_share_fields(void *p) {
    mxy_obj *o = (mxy_obj *)p;
    if (o->type->share) o->type->share(o);
}

/* marks the object shared, then what its fields hold */
MXY_FN void mxy_obj_share(void *p) {
    mxy_obj *o = (mxy_obj *)p;
#ifdef MXY_CYCLES
    if (mxy_cyc_visit) {
        if (o) mxy_cyc_visit(o);
        return;
    }
#endif
    if (!o) return;
    uint64_t c = __atomic_load_n(&o->count, __ATOMIC_RELAXED);
    if (!MXY_OBJ_PLAIN(c)) return;
    if (!o->type->sendable && mxy_share_why) mxy_obj_unsendable(o);
    __atomic_fetch_or(&o->count, MXY_OBJ_SHARED, __ATOMIC_RELAXED);
    /* behind a weak field the fields may be gone already */
    if (o->type->share && (c & MXY_OBJ_STRONG_MASK)) mxy_share_deep(o, mxy_obj_share_fields);
}

MXY_INLINE int mxy_obj_is_shared(void *p) {
    return p && !MXY_OBJ_PLAIN(__atomic_load_n(&((mxy_obj *)p)->count, __ATOMIC_RELAXED));
}

/* unowned fields. Release builds store a plain pointer and count nothing. Debug
   builds also hold a weak count, so an object whose last strong reference goes
   stays behind as a tombstone (fields dropped, memory kept) and a read through
   the field can tell it is gone instead of reading freed memory */
MXY_INLINE void *mxy_obj_unowned_retain(void *p) {
#if MXY_DEBUG
    mxy_obj_weak_retain(p);
#endif
    return p;
}

MXY_INLINE void mxy_obj_unowned_release(void *p) {
#if MXY_DEBUG
    mxy_obj_weak_release(p);
#else
    (void)p;
#endif
}

MXY_INLINE void *mxy_obj_unowned_get(void *p, const char *loc) {
#if MXY_DEBUG
    mxy_obj *o = (mxy_obj *)p;
    if (o && !(__atomic_load_n(&o->count, __ATOMIC_ACQUIRE) & (MXY_OBJ_STRONG_MASK | MXY_OBJ_IMMORTAL)))
        mxy_panic(loc, "read through a dead unowned reference");
#ifdef MXY_CYCLES
    if (o && MXY_OBJ_PLAIN(__atomic_load_n(&o->count, __ATOMIC_RELAXED)) && mxy_cyc_gone(o))
        mxy_panic(loc, "read through an unowned reference to an object the cycle collector is freeing");
#endif
#else
    (void)loc;
#endif
    return p;
}

MXY_FN void mxy_copy_obj(void *dst, const void *src) { *(void **)dst = mxy_obj_retain(*(void *const *)src); }
MXY_FN void mxy_drop_obj(void *p) { mxy_obj_release(*(void **)p); }
MXY_FN void mxy_fmtp_obj(mxy_buf *b, const void *p, int nested) {
    (void)nested;
    const mxy_obj *o = *(mxy_obj *const *)p;
    if (!o) mxy_buf_puts(b, "null");
    else if (o->type->fmt) o->type->fmt(b, o);
    else mxy_buf_printf(b, "%s@%p", o->type->name ? o->type->name : "object", (const void *)o);
}
MXY_FN void mxy_share_obj(const void *p) { mxy_obj_share(*(void *const *)p); }
static const mxy_vw mxy_vw_obj __attribute__((unused)) = {sizeof(void *), mxy_copy_obj, mxy_drop_obj, mxy_eq_ptr, mxy_hash_ptr, mxy_cmp_ptr, mxy_fmtp_obj, "ref", mxy_share_obj};
