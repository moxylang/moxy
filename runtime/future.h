/* moxy runtime: Future handles. A call to a Future<T> function spawns a task on
   the pool (pool.h) and returns its handle; handles are reference counted, and
   dropping the last one cancels the task. */
#ifdef MXY_THREADS
MXY_FN mxy_future *mxy_future_spawn(const mxy_vw *vw, void *args, void (*run)(void *, void *),
                                    void (*drop_args)(void *)) {
    mxy_pool_start();
#ifdef MXY_GATES
    mxy_gate_adopted(); /* the handle is on the heap, held by the code of a gate (runtime/arena.h) */
#endif
    size_t head = (sizeof(mxy_future) + 15) & ~(size_t)15;
    mxy_future *f = (mxy_future *)mxy_zalloc(head + (vw->size ? vw->size : 1));
    f->refs = 2;
    f->handles = 1;
    f->vw = vw;
    f->args = args;
    f->run = run;
    f->drop_args = drop_args;
    f->result = (char *)f + head;
    if (mxy_ndirty) mxy_globals_share();
    mxy_pool_submit(f);
    return f;
}

/* what a cancelled task's await sees in place of a result it won't wait for:
   a zero value, which every managed type reads as empty */
static MXY_TLS char *mxy_zero_buf;
static MXY_TLS size_t mxy_zero_cap;

MXY_FN void *mxy_zero_result(size_t n) {
    if (n > mxy_zero_cap || !mxy_zero_buf) {
        free(mxy_zero_buf);
        mxy_zero_buf = (char *)mxy_zalloc(n);
        mxy_zero_cap = n;
    }
    return mxy_zero_buf;
}

/* sleeps until a task running on another thread finishes, or this one is cancelled */
MXY_FN void *mxy_future_wait(mxy_future *f) {
    mxy_parker *p = mxy_parker_self();
    mxy_waiter w = {p, NULL};
    mxy_lock *l = mxy_task_stripe(f);
    mxy_lock_take(l);
    int done = __atomic_load_n(&f->state, __ATOMIC_ACQUIRE) == MXY_TASK_DONE;
    if (!done) {
        w.next = f->waiters;
        f->waiters = &w;
    }
    mxy_lock_give(l);
    if (done) return f->result;
    mxy_block_begin();
    mxy_lock_take(&p->lock);
    while (__atomic_load_n(&f->state, __ATOMIC_ACQUIRE) != MXY_TASK_DONE && !mxy_cancelled())
        mxy_park(p);
    mxy_lock_give(&p->lock);
    mxy_block_end();
    mxy_lock_take(l);
    for (mxy_waiter **pp = &f->waiters; *pp; pp = &(*pp)->next)
        if (*pp == &w) {
            *pp = w.next;
            break;
        }
    mxy_lock_give(l);
    if (__atomic_load_n(&f->state, __ATOMIC_ACQUIRE) == MXY_TASK_DONE) return f->result;
    return mxy_zero_result(f->vw->size);
}

/* the result, borrowed from the task; a task nobody started yet runs here */
MXY_FN void *mxy_future_await(mxy_future *f, const char *loc) {
    if (!f) mxy_panic(loc, "await on a null future");
    int s = __atomic_load_n(&f->state, __ATOMIC_ACQUIRE);
    if (s == MXY_TASK_DONE) return f->result;
    if (mxy_cancelled()) return mxy_zero_result(f->vw->size);
    if (s == MXY_TASK_QUEUED &&
        __atomic_compare_exchange_n(&f->state, &s, MXY_TASK_RUNNING, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        mxy_task_run(f);
        return f->result;
    }
    return mxy_future_wait(f);
}

MXY_INLINE mxy_future *mxy_future_retain(mxy_future *f) {
    if (f) {
        __atomic_fetch_add(&f->handles, 1, __ATOMIC_RELAXED);
        __atomic_fetch_add(&f->refs, 1, __ATOMIC_RELAXED);
    }
    return f;
}

MXY_FN void mxy_future_release(mxy_future *f) {
    if (!f) return;
    if (__atomic_sub_fetch(&f->handles, 1, __ATOMIC_ACQ_REL) == 0) mxy_task_cancel(f);
    mxy_task_unref(f);
}

MXY_FN void mxy_copy_future(void *dst, const void *src) { *(mxy_future **)dst = mxy_future_retain(*(mxy_future *const *)src); }
MXY_FN void mxy_drop_future(void *p) { mxy_future_release(*(mxy_future **)p); }
static const mxy_vw mxy_vw_future __attribute__((unused)) = {sizeof(mxy_future *), mxy_copy_future, mxy_drop_future, mxy_eq_ptr, mxy_hash_ptr, NULL, NULL, "future", NULL};
#else
typedef struct mxy_future mxy_future;
#endif

static const mxy_vw mxy_vw_void __attribute__((unused)) = {0, NULL, NULL, NULL, NULL, NULL, NULL, "void", NULL};
