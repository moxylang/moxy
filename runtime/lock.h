/* moxy runtime: lock (obj) { ... } on a shared ref struct. Each object gets
   its mutex the first time it is locked (the hidden __lock field holds it),
   and a task may lock an object it already holds. Leaving the outermost
   block marks what the fields now hold shared (and the globals this thread
   wrote, core.h) before other threads can take the lock and see it.
   The holder is a parker: one per thread, or per task on a fiber (fiber.h),
   so two tasks taking turns on one worker don't count as one holder. While
   it holds a lock a task waits by sleeping its thread, not by switching.
   Programs that start no threads have nothing to exclude, so there the calls
   do nothing. */
#ifdef MXY_THREADS
typedef struct mxy_olock {
    mxy_lock lock;
    const void *owner; /* the holder's parker, or NULL */
    int64_t depth;
} mxy_olock;

/* the running code took (1) or gave back (-1) a lock: std/sync calls it too */
MXY_FN void mxy_hold(int d) { mxy_parker_self()->holds += d; }

MXY_FN mxy_olock *mxy_olock_get(mxy_olock **slot) {
    mxy_olock *l = __atomic_load_n(slot, __ATOMIC_ACQUIRE);
    if (l) return l;
    mxy_olock *n = (mxy_olock *)mxy_zalloc(sizeof(mxy_olock));
    mxy_lock_init(&n->lock);
    if (__atomic_compare_exchange_n(slot, &l, n, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return n;
    mxy_lock_free(&n->lock);
    free(n);
    return l;
}

MXY_FN void mxy_obj_lock(mxy_olock **slot) {
    mxy_olock *l = mxy_olock_get(slot);
    mxy_parker *me = mxy_parker_self();
    if (__atomic_load_n(&l->owner, __ATOMIC_RELAXED) == me) {
        l->depth++;
        return;
    }
    mxy_lock_take(&l->lock);
    __atomic_store_n(&l->owner, me, __ATOMIC_RELAXED);
    l->depth = 1;
    me->holds++;
}

MXY_FN void mxy_obj_unlock(void *o, mxy_olock **slot) {
    mxy_olock *l = __atomic_load_n(slot, __ATOMIC_ACQUIRE);
    if (--l->depth) return;
    if (mxy_ndirty) mxy_globals_share();
    if (mxy_obj_is_shared(o)) {
        const char *prev = mxy_share_enter("stored in a shared ref struct");
        mxy_share_deep(o, mxy_obj_share_fields);
        mxy_share_leave(prev);
    }
    __atomic_store_n(&l->owner, NULL, __ATOMIC_RELAXED);
    mxy_my_parker->holds--;
    mxy_lock_give(&l->lock);
}

MXY_FN void mxy_olock_free(mxy_olock *l) {
    if (!l) return;
    mxy_lock_free(&l->lock);
    free(l);
}
#else
typedef struct mxy_olock mxy_olock;

MXY_INLINE void mxy_obj_lock(mxy_olock **slot) { (void)slot; }
MXY_INLINE void mxy_obj_unlock(void *o, mxy_olock **slot) {
    (void)o;
    (void)slot;
}
MXY_INLINE void mxy_olock_free(mxy_olock *l) { (void)l; }
MXY_INLINE void mxy_hold(int d) { (void)d; }
#endif
