/* moxy runtime: ref objects (shared, reference counted, with weak references)

   Every object starts with a 16-byte header: one count word and a pointer to
   its type's static descriptor. The count word holds

     bits  0-30  strong references
     bit  31     MXY_OBJ_SHARED, reserved for non-atomic counting (roadmap
                 M2): set when the object becomes reachable from another
                 thread, and only then would counts need atomics. Nothing sets
                 it yet; every count operation is atomic.
     bits 32-62  weak references, plus one held collectively by all strong ones
     bit  63     MXY_OBJ_IMMORTAL: counts never change, the object is never freed

   Fields are dropped when the last strong reference goes; memory is freed when
   the last weak one goes. */
typedef struct mxy_type {
    void (*drop)(void *self);
    void (*fmt)(mxy_buf *b, const void *self);
    const char *name;
    size_t size;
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

MXY_FN void *mxy_obj_new(const mxy_type *t) {
    mxy_obj *o = (mxy_obj *)mxy_zalloc(t->size);
    o->count = MXY_OBJ_STRONG | MXY_OBJ_WEAK;
    o->type = t;
    return o;
}

MXY_INLINE void mxy_obj_count_add(mxy_obj *o, uint64_t n) {
    if (!(__atomic_load_n(&o->count, __ATOMIC_RELAXED) & MXY_OBJ_IMMORTAL))
        __atomic_fetch_add(&o->count, n, __ATOMIC_RELAXED);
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
    if (!o || (__atomic_load_n(&o->count, __ATOMIC_RELAXED) & MXY_OBJ_IMMORTAL)) return;
    if (!(__atomic_sub_fetch(&o->count, MXY_OBJ_WEAK, __ATOMIC_ACQ_REL) & MXY_OBJ_WEAK_MASK)) free(o);
}

/* the last strong reference is gone: drop the fields, then give up the weak
   reference all strong ones shared. With no other weak references nothing can
   reach the object any more, so it is freed without another atomic. */
MXY_FN void mxy_obj_finish(void *p) {
    mxy_obj *o = (mxy_obj *)p;
    if (o->type->drop) o->type->drop(o);
    if (__atomic_load_n(&o->count, __ATOMIC_ACQUIRE) == MXY_OBJ_WEAK) free(o);
    else mxy_obj_weak_release(o);
}

MXY_FN void mxy_obj_release(void *p) {
    mxy_obj *o = (mxy_obj *)p;
    if (!o || (__atomic_load_n(&o->count, __ATOMIC_RELAXED) & MXY_OBJ_IMMORTAL)) return;
    if (__atomic_sub_fetch(&o->count, MXY_OBJ_STRONG, __ATOMIC_ACQ_REL) & MXY_OBJ_STRONG_MASK) return;
    mxy_drop_deep(o, mxy_obj_finish);
}

/* strong reference from a weak one, or NULL once the object is gone */
MXY_FN void *mxy_obj_weak_load(void *p) {
    mxy_obj *o = (mxy_obj *)p;
    if (!o) return NULL;
    uint64_t c = __atomic_load_n(&o->count, __ATOMIC_ACQUIRE);
    if (c & MXY_OBJ_IMMORTAL) return o;
    while (c & MXY_OBJ_STRONG_MASK)
        if (__atomic_compare_exchange_n(&o->count, &c, c + MXY_OBJ_STRONG, 1, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            return o;
    return NULL;
}

/* a weak field read through (`n.parent.name`): the object must still be alive */
MXY_FN void *mxy_obj_weak_get(void *p, const char *loc) {
    void *o = mxy_obj_weak_load(p);
    if (!o) mxy_panic(loc, "read through a %s weak reference", p ? "dead" : "null");
    return o;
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
static const mxy_vw mxy_vw_obj __attribute__((unused)) = {sizeof(void *), mxy_copy_obj, mxy_drop_obj, mxy_eq_ptr, mxy_hash_ptr, mxy_cmp_ptr, mxy_fmtp_obj, "ref"};
