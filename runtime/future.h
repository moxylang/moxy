/* moxy runtime: Future handles. A call to a Future<T> function spawns a task on
   the pool (pool.h) and returns its handle; handles are reference counted, and
   dropping the last one cancels the task. */
#if defined(MXY_THREADS)
typedef struct mxy_combine mxy_combine;
struct mxy_combine {
    struct mxy_future **fs;
    int64_t n;
    const mxy_vw *vw;
    int64_t ms;
    int64_t tag;
    int64_t val;
    const char *loc;
};
#endif
#if !defined(MXY_THREADS)
typedef struct mxy_future mxy_future;
#endif
#if defined(MXY_THREADS)
MXY_FN struct mxy_future *mxy_future_make(const mxy_vw *vw, void *args, void (*run)(void *, void *), void (*drop_args)(void *)) {
    mxy_pool_start();
#ifdef MXY_GATES
    mxy_gate_adopted();
#endif
    size_t head = ((sizeof(struct mxy_future) + 15) & (~((size_t)15)));
    struct mxy_future *f = ((struct mxy_future *)mxy_zalloc((head + (vw->size ? vw->size : 1))));
    (f->refs = 2);
    (f->handles = 1);
    (f->vw = vw);
    (f->args = args);
    (f->run = run);
    (f->drop_args = drop_args);
    (f->result = (((char *)f) + head));
    if (mxy_ndirty) mxy_globals_share();
    return f;
}

MXY_FN struct mxy_future *mxy_future_spawn(const mxy_vw *vw, void *args, void (*run)(void *, void *), void (*drop_args)(void *)) {
    struct mxy_future *f = mxy_future_make(vw, args, run, drop_args);
    mxy_pool_submit(f);
    return f;
}

static MXY_TLS char *mxy_zero_buf __attribute__((unused));
static MXY_TLS size_t mxy_zero_cap __attribute__((unused));
MXY_FN void *mxy_zero_result(size_t n) {
    if ((n > mxy_zero_cap) || (!mxy_zero_buf)) {
        free(mxy_zero_buf);
        (mxy_zero_buf = ((char *)mxy_zalloc(n)));
        (mxy_zero_cap = n);
    }
    return mxy_zero_buf;
}

MXY_FN void *mxy_future_wait(struct mxy_future *f) {
    mxy_parker *p = mxy_parker_self();
    mxy_waiter w = {p, NULL};
    mxy_lock *l = mxy_task_stripe(f);
    mxy_lock_take(l);
    int done = (__atomic_load_n((&f->state), __ATOMIC_ACQUIRE) == MXY_TASK_DONE);
    if (!done) {
        (w.next = f->waiters);
        (f->waiters = (&w));
    }
    mxy_lock_give(l);
    if (done) return f->result;
    mxy_block_begin();
    mxy_lock_take((&p->lock));
    while ((__atomic_load_n((&f->state), __ATOMIC_ACQUIRE) < MXY_TASK_DONE) && (!mxy_cancelled())) {
        mxy_park(p);
    }
    mxy_lock_give((&p->lock));
    mxy_block_end();
    mxy_lock_take(l);
    for (mxy_waiter **pp = (&f->waiters); *pp; (pp = (&(*pp)->next)))
        if ((*pp) == (&w)) {
            ((*pp) = w.next);
            break;
        }
    mxy_lock_give(l);
    if (__atomic_load_n((&f->state), __ATOMIC_ACQUIRE) == MXY_TASK_DONE) return f->result;
    return mxy_zero_result(f->vw->size);
}

MXY_FN MXY_NORETURN void mxy_future_astray(const char *loc, const char *what) {
    mxy_panic(loc, "%s an async call's Future on a thread other than the one that called it; it stays on that thread " "(await it there, or make the work a Future function)", what);
}

MXY_FN void mxy_actor_wait_begin(struct mxy_future *f, const char *loc);
MXY_FN void mxy_actor_wait_end(void);
MXY_FN void *mxy_future_settled(struct mxy_future *f, void *r, const char *loc) {
    if ((__atomic_load_n((&f->state), __ATOMIC_ACQUIRE) == MXY_TASK_DONE) && __builtin_expect((f->failed != NULL), 0)) {
        __atomic_store_n((&f->reported), 1, __ATOMIC_RELEASE);
        char what[256];
        snprintf(what, sizeof(what), "%s, awaited", (f->what ? f->what : "a task"));
        mxy_repanic(f->failed, what, loc);
    }
    return r;
}

MXY_FN void *mxy_future_get(struct mxy_future *f, const char *loc) {
    if (!f) mxy_panic(loc, "await on a null future");
    if (f->home && (f->home != (&mxy_thread_tag))) mxy_future_astray(loc, "await on");
    int s = __atomic_load_n((&f->state), __ATOMIC_ACQUIRE);
    if (s == MXY_TASK_DONE) return f->result;
    if (mxy_cancelled() || (s == MXY_TASK_SKIPPED)) return mxy_zero_result(f->vw->size);
    if (f->home && (!mxy_on_fiber())) mxy_async_stuck(loc);
    if ((s == MXY_TASK_QUEUED) && __atomic_compare_exchange_n((&f->state), (&s), MXY_TASK_RUNNING, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        mxy_task_run(f);
        return f->result;
    }
    int noted = ((f->mbox && mxy_cur_task) && mxy_cur_task->mbox);
    if (noted) mxy_actor_wait_begin(f, loc);
    void *r = mxy_future_wait(f);
    if (noted) mxy_actor_wait_end();
    return r;
}

MXY_FN void *mxy_future_await(struct mxy_future *f, const char *loc) {
    return mxy_future_settled(f, mxy_future_get(f, loc), loc);
}

MXY_FN int mxy_future_pass_failure(struct mxy_future *from) {
    if ((__atomic_load_n((&from->state), __ATOMIC_ACQUIRE) != MXY_TASK_DONE) || (!from->failed)) return 0;
    struct mxy_future *me = mxy_cur_task;
    __atomic_store_n((&from->reported), 1, __ATOMIC_RELEASE);
    if (me && (!me->failed)) {
        size_t n = (strlen(from->failed) + 1);
        (me->failed = ((char *)mxy_alloc(n)));
        memcpy(me->failed, from->failed, n);
        (me->what = from->what);
        (me->sent = from->sent);
    }
    return 1;
}

MXY_INLINE struct mxy_future *mxy_future_retain(struct mxy_future *f) {
    if (f) {
        __atomic_fetch_add((&f->handles), 1, __ATOMIC_RELAXED);
        __atomic_fetch_add((&f->refs), 1, __ATOMIC_RELAXED);
    }
    return f;
}

MXY_FN void mxy_future_release(struct mxy_future *f) {
    if (!f) return;
    if (__atomic_sub_fetch((&f->handles), 1, __ATOMIC_ACQ_REL) == 0) {
        mxy_task_cancel(f);
        if ((__atomic_load_n((&f->state), __ATOMIC_ACQUIRE) == MXY_TASK_DONE) && f->failed) mxy_task_report(f);
    }
    mxy_task_unref(f);
}

MXY_FN void mxy_future_share(struct mxy_future *f) {
#ifdef MXY_CYCLES
    if (mxy_cyc_visit) return;
#endif
    if ((f && f->home) && mxy_share_why) {
        mxy_panic(mxy_here, "an async call's Future crossed into another thread (%s); it stays on the thread that called it", mxy_share_why);
    }
}

MXY_FN void mxy_copy_future(void *dst, const void *src) {
    ((*((struct mxy_future **)dst)) = mxy_future_retain((*((struct mxy_future *const *)src))));
}

MXY_FN void mxy_drop_future(void *p) {
    mxy_future_release((*((struct mxy_future **)p)));
}

MXY_FN void mxy_share_future(const void *p) {
    mxy_future_share((*((struct mxy_future *const *)p)));
}

static const mxy_vw mxy_vw_future __attribute__((unused)) = {sizeof(struct mxy_future *), mxy_copy_future, mxy_drop_future, mxy_eq_ptr, mxy_hash_ptr, NULL, NULL, "future", mxy_share_future};
#endif
static const mxy_vw mxy_vw_void __attribute__((unused)) = {0, NULL, NULL, NULL, NULL, NULL, NULL, "void", NULL};
#if defined(MXY_THREADS)
MXY_FN int mxy_future_any(struct mxy_future **fs, int64_t n, double deadline, const char *loc) {
    mxy_parker *p = mxy_parker_self();
    mxy_waiter few[8];
    mxy_waiter *ws = ((n <= 8) ? few : ((mxy_waiter *)mxy_alloc((((size_t)n) * sizeof(mxy_waiter)))));
    int found = (-1);
    for (int64_t i = 0; i < n; (i++)) {
        struct mxy_future *f = fs[i];
        if (f->home && (f->home != (&mxy_thread_tag))) mxy_future_astray(loc, "waiting on");
        mxy_lock *l = mxy_task_stripe(f);
        mxy_lock_take(l);
        (ws[i].parker = p);
        (ws[i].next = f->waiters);
        (f->waiters = (&ws[i]));
        mxy_lock_give(l);
    }
    mxy_block_begin();
    mxy_lock_take((&p->lock));
    for (; ; ) {
        for (int64_t i = 0; (i < n) && (found < 0); (i++))
            if (__atomic_load_n((&fs[i]->state), __ATOMIC_ACQUIRE) >= MXY_TASK_DONE) (found = ((int)i));
        if (found >= 0) break;
        if (mxy_cancelled()) {
            (found = (-2));
            break;
        }
        if (deadline <= 0) {
            mxy_park(p);
            continue;
        }
        if ((deadline - mxy_now_ms()) <= 0) break;
        mxy_park_until(p, deadline);
    }
    mxy_lock_give((&p->lock));
    mxy_block_end();
    for (int64_t i = 0; i < n; (i++)) {
        mxy_lock *l = mxy_task_stripe(fs[i]);
        mxy_lock_take(l);
        for (mxy_waiter **pp = (&fs[i]->waiters); *pp; (pp = (&(*pp)->next)))
            if ((*pp) == (&ws[i])) {
                ((*pp) = ws[i].next);
                break;
            }
        mxy_lock_give(l);
    }
    if (ws != few) free(ws);
    return found;
}

MXY_FN void mxy_combine_drop(void *a) {
    mxy_combine *c = ((mxy_combine *)a);
    for (int64_t i = 0; i < c->n; (i++)) mxy_future_release(c->fs[i]);
    free(c->fs);
}

MXY_FN struct mxy_future *mxy_combine_start(struct mxy_future **fs, int64_t n, const mxy_vw *vw, const mxy_vw *out, void (*run)(void *, void *), int64_t ms, int64_t tag, int64_t val, const char *loc) {
    mxy_combine *c = ((mxy_combine *)mxy_zalloc(sizeof(mxy_combine)));
    (c->fs = ((struct mxy_future **)mxy_alloc((((size_t)(n ? n : 1)) * sizeof(struct mxy_future *)))));
    for (int64_t i = 0; i < n; (i++)) {
        if (!fs[i]) mxy_panic(loc, "a null future in %s", ((ms >= 0) ? "timeout" : "all or race"));
        (c->fs[i] = mxy_future_retain(fs[i]));
    }
    (c->n = n);
    (c->vw = vw);
    (c->ms = ms);
    (c->tag = tag);
    (c->val = val);
    (c->loc = loc);
    return mxy_async_spawn(out, c, run, mxy_combine_drop);
}

MXY_FN void mxy_all_run(void *a, void *out) {
    mxy_combine *c = ((mxy_combine *)a);
    mxy_list *l = (c->vw->size ? mxy_list_new(c->vw, c->n) : NULL);
    for (int64_t i = 0; i < c->n; (i++)) {
        void *r = mxy_future_get(c->fs[i], c->loc);
        if (mxy_future_pass_failure(c->fs[i])) break;
        if (l) mxy_list_push((&l), c->vw, r, 0);
    }
    if (l) memcpy(out, (&l), sizeof(l));
}

MXY_FN struct mxy_future *mxy_future_all(struct mxy_future **fs, int64_t n, const mxy_vw *vw, const char *loc) {
    return mxy_combine_start(fs, n, vw, (vw->size ? (&mxy_vw_list) : (&mxy_vw_void)), mxy_all_run, (-1), (-1), 0, loc);
}

MXY_FN void mxy_race_run(void *a, void *out) {
    mxy_combine *c = ((mxy_combine *)a);
    int i = mxy_future_any(c->fs, c->n, 0, c->loc);
    if (i < 0) return;
    if (mxy_future_pass_failure(c->fs[i])) (i = (-1));
    else
        if (c->vw->size && (__atomic_load_n((&c->fs[i]->state), __ATOMIC_ACQUIRE) == MXY_TASK_DONE))
            mxy_vw_copy(c->vw, out, c->fs[i]->result);
    for (int64_t k = 0; k < c->n; (k++))
        if (k != i) mxy_task_cancel(c->fs[k]);
}

MXY_FN struct mxy_future *mxy_future_race(struct mxy_future **fs, int64_t n, const mxy_vw *vw, const char *loc) {
    if (n == 0) mxy_panic(loc, "race of no futures: nothing could finish first");
    return mxy_combine_start(fs, n, vw, vw, mxy_race_run, (-1), (-1), 0, loc);
}

MXY_FN void mxy_timeout_run(void *a, void *out) {
    mxy_combine *c = ((mxy_combine *)a);
    struct mxy_future *f = c->fs[0];
    int i = mxy_future_any(c->fs, 1, ((mxy_now_ms() + ((double)c->ms)) + 0.001), c->loc);
    if ((i == 0) && mxy_future_pass_failure(f)) return;
    if ((i == 0) && (__atomic_load_n((&f->state), __ATOMIC_ACQUIRE) == MXY_TASK_DONE)) {
        if (c->tag >= 0) (((char *)out)[c->tag] = 1);
        if (c->vw->size) mxy_vw_copy(c->vw, (((char *)out) + c->val), f->result);
        return;
    }
    if (i == (-1)) mxy_task_cancel(f);
}

MXY_FN struct mxy_future *mxy_future_timeout(struct mxy_future *f, int64_t ms, const mxy_vw *vw, const mxy_vw *out, int64_t tag, int64_t val, const char *loc) {
    if (!f) mxy_panic(loc, "timeout on a null future");
    return mxy_combine_start((&f), 1, vw, out, mxy_timeout_run, ((ms < 0) ? 0 : ms), tag, val, loc);
}

MXY_FN void mxy_result_run(void *a, void *out) {
    mxy_combine *c = ((mxy_combine *)a);
    struct mxy_future *f = c->fs[0];
    void *r = mxy_future_get(f, c->loc);
    if ((__atomic_load_n((&f->state), __ATOMIC_ACQUIRE) == MXY_TASK_DONE) && f->failed) {
        __atomic_store_n((&f->reported), 1, __ATOMIC_RELEASE);
        mxy_buf b = {0};
        mxy_buf_printf((&b), "%s\n  in %s", f->failed, (f->what ? f->what : "a task"));
        mxy_str e = mxy_str_from_buf((&b));
        memcpy((((char *)out) + c->ms), (&e), sizeof(e));
        return;
    }
    if (mxy_cancelled() && (__atomic_load_n((&f->state), __ATOMIC_ACQUIRE) != MXY_TASK_DONE)) {
        mxy_str e = mxy_str_from("cancelled before it finished");
        memcpy((((char *)out) + c->ms), (&e), sizeof(e));
        return;
    }
    (((char *)out)[c->tag] = 1);
    if (c->vw->size) mxy_vw_copy(c->vw, (((char *)out) + c->val), r);
}

MXY_FN struct mxy_future *mxy_future_result(struct mxy_future *f, const mxy_vw *vw, const mxy_vw *out, int64_t ok, int64_t val, int64_t err, const char *loc) {
    if (!f) mxy_panic(loc, "result() on a null future");
    return mxy_combine_start((&f), 1, vw, out, mxy_result_run, err, ok, val, loc);
}

#endif
