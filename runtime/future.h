/* moxy runtime: Future handles. A call to a Future<T> function spawns a task on
   the pool (pool.h) and returns its handle; handles are reference counted, and
   dropping the last one cancels the task. */
#ifdef MXY_THREADS
/* a task not yet submitted: mxy_pool_submit runs it */
MXY_FN mxy_future *mxy_future_make(const mxy_vw *vw, void *args, void (*run)(void *, void *), void (*drop_args)(void *)) {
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
    return f;
}

MXY_FN mxy_future *mxy_future_spawn(const mxy_vw *vw, void *args, void (*run)(void *, void *),
                                    void (*drop_args)(void *)) {
    mxy_future *f = mxy_future_make(vw, args, run, drop_args);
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
    while (__atomic_load_n(&f->state, __ATOMIC_ACQUIRE) < MXY_TASK_DONE && !mxy_cancelled())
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

/* an async call's Future used on a thread other than the one that made it */
MXY_FN MXY_NORETURN void mxy_future_astray(const char *loc, const char *what) {
    mxy_panic(loc, "%s an async call's Future on a thread other than the one that called it; it stays on that thread "
                   "(await it there, or make the work a Future function)", what);
}

MXY_FN void mxy_actor_wait_begin(mxy_future *f, const char *loc);
MXY_FN void mxy_actor_wait_end(void);

/* a failed message or spawn block: its panic, raised again in the awaiter */
MXY_FN void *mxy_future_settled(mxy_future *f, void *r, const char *loc) {
    if (__atomic_load_n(&f->state, __ATOMIC_ACQUIRE) == MXY_TASK_DONE && __builtin_expect(f->failed != NULL, 0)) {
        __atomic_store_n(&f->reported, 1, __ATOMIC_RELEASE);
        char what[256];
        snprintf(what, sizeof what, "%s, awaited", f->what ? f->what : "a task");
        mxy_repanic(f->failed, what, loc);
    }
    return r;
}

/* the result, borrowed from the task, without looking at a failure; a task
   nobody started yet runs here */
MXY_FN void *mxy_future_get(mxy_future *f, const char *loc) {
    if (!f) mxy_panic(loc, "await on a null future");
    if (f->home && f->home != &mxy_thread_tag) mxy_future_astray(loc, "await on");
    int s = __atomic_load_n(&f->state, __ATOMIC_ACQUIRE);
    if (s == MXY_TASK_DONE) return f->result;
    if (mxy_cancelled() || s == MXY_TASK_SKIPPED) return mxy_zero_result(f->vw->size);
    if (f->home && !mxy_on_fiber()) mxy_async_stuck(loc);
    if (s == MXY_TASK_QUEUED &&
        __atomic_compare_exchange_n(&f->state, &s, MXY_TASK_RUNNING, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        mxy_task_run(f);
        return f->result;
    }
    /* an actor's message awaited by another actor's: the wait is noted, so
       one that closes a cycle of actors awaiting each other panics */
    int noted = f->mbox && mxy_cur_task && mxy_cur_task->mbox;
    if (noted) mxy_actor_wait_begin(f, loc);
    void *r = mxy_future_wait(f);
    if (noted) mxy_actor_wait_end();
    return r;
}

MXY_FN void *mxy_future_await(mxy_future *f, const char *loc) { return mxy_future_settled(f, mxy_future_get(f, loc), loc); }

/* a combinator's input failed: the combinator fails the same way */
MXY_FN int mxy_future_pass_failure(mxy_future *from) {
    if (__atomic_load_n(&from->state, __ATOMIC_ACQUIRE) != MXY_TASK_DONE || !from->failed) return 0;
    mxy_future *me = mxy_cur_task;
    __atomic_store_n(&from->reported, 1, __ATOMIC_RELEASE);
    if (me && !me->failed) {
        size_t n = strlen(from->failed) + 1;
        me->failed = (char *)mxy_alloc(n);
        memcpy(me->failed, from->failed, n);
        me->what = from->what;
        me->sent = from->sent;
    }
    return 1;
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
    if (__atomic_sub_fetch(&f->handles, 1, __ATOMIC_ACQ_REL) == 0) {
        mxy_task_cancel(f);
        if (__atomic_load_n(&f->state, __ATOMIC_ACQUIRE) == MXY_TASK_DONE && f->failed) mxy_task_report(f);
    }
    mxy_task_unref(f);
}

/* a Future crossing into another thread: a pool task's may, an async call's may not */
MXY_FN void mxy_future_share(mxy_future *f) {
#ifdef MXY_CYCLES
    if (mxy_cyc_visit) return;
#endif
    if (f && f->home && mxy_share_why) {
        mxy_panic(mxy_here, "an async call's Future crossed into another thread (%s); it stays on the thread that called it",
                  mxy_share_why);
    }
}

MXY_FN void mxy_copy_future(void *dst, const void *src) { *(mxy_future **)dst = mxy_future_retain(*(mxy_future *const *)src); }
MXY_FN void mxy_drop_future(void *p) { mxy_future_release(*(mxy_future **)p); }
MXY_FN void mxy_share_future(const void *p) { mxy_future_share(*(mxy_future *const *)p); }
static const mxy_vw mxy_vw_future __attribute__((unused)) = {sizeof(mxy_future *), mxy_copy_future, mxy_drop_future, mxy_eq_ptr, mxy_hash_ptr, NULL, NULL, "future", mxy_share_future};
#else
typedef struct mxy_future mxy_future;
#endif

static const mxy_vw mxy_vw_void __attribute__((unused)) = {0, NULL, NULL, NULL, NULL, NULL, NULL, "void", NULL};

#ifdef MXY_THREADS
/* Combinators: all(), race() and f.timeout(ms) are async calls (loop.h) whose
   bodies wait on the Futures they were given */

/* waits until one of fs[0..n) is done (or will never run), the deadline
   passes (when > 0) or the running code is cancelled: the index of a done
   one, -1 on time, -2 when cancelled. Waiting claims nothing: a task that
   no thread has started stays in its queue */
MXY_FN int mxy_future_any(mxy_future **fs, int64_t n, double deadline, const char *loc) {
    mxy_parker *p = mxy_parker_self();
    mxy_waiter few[8];
    mxy_waiter *ws = n <= 8 ? few : (mxy_waiter *)mxy_alloc((size_t)n * sizeof(mxy_waiter));
    int found = -1;
    for (int64_t i = 0; i < n; i++) {
        mxy_future *f = fs[i];
        if (f->home && f->home != &mxy_thread_tag) mxy_future_astray(loc, "waiting on");
        mxy_lock *l = mxy_task_stripe(f);
        mxy_lock_take(l);
        ws[i].parker = p;
        ws[i].next = f->waiters;
        f->waiters = &ws[i];
        mxy_lock_give(l);
    }
    mxy_block_begin();
    mxy_lock_take(&p->lock);
    for (;;) {
        for (int64_t i = 0; i < n && found < 0; i++)
            if (__atomic_load_n(&fs[i]->state, __ATOMIC_ACQUIRE) >= MXY_TASK_DONE) found = (int)i;
        if (found >= 0) break;
        if (mxy_cancelled()) {
            found = -2;
            break;
        }
        if (deadline <= 0) {
            mxy_park(p);
            continue;
        }
        double left = deadline - mxy_now_ms();
        if (left <= 0) break;
        mxy_park_ms(p, (int64_t)left + 1);
    }
    mxy_lock_give(&p->lock);
    mxy_block_end();
    for (int64_t i = 0; i < n; i++) {
        mxy_lock *l = mxy_task_stripe(fs[i]);
        mxy_lock_take(l);
        for (mxy_waiter **pp = &fs[i]->waiters; *pp; pp = &(*pp)->next)
            if (*pp == &ws[i]) {
                *pp = ws[i].next;
                break;
            }
        mxy_lock_give(l);
    }
    if (ws != few) free(ws);
    return found;
}

typedef struct {
    mxy_future **fs;
    int64_t n;
    const mxy_vw *vw; /* the element: what each Future yields */
    int64_t ms;
    int64_t tag, val; /* timeout: where the T? keeps its flag (-1: none, a pointer) and its value */
    const char *loc;
} mxy_combine;

MXY_FN void mxy_combine_drop(void *a) {
    mxy_combine *c = (mxy_combine *)a;
    for (int64_t i = 0; i < c->n; i++) mxy_future_release(c->fs[i]);
    free(c->fs);
}

MXY_FN mxy_future *mxy_combine_start(mxy_future **fs, int64_t n, const mxy_vw *vw, const mxy_vw *out,
                                     void (*run)(void *, void *), int64_t ms, int64_t tag, int64_t val, const char *loc) {
    mxy_combine *c = (mxy_combine *)mxy_zalloc(sizeof(mxy_combine));
    c->fs = (mxy_future **)mxy_alloc((size_t)(n ? n : 1) * sizeof(mxy_future *));
    for (int64_t i = 0; i < n; i++) {
        if (!fs[i]) mxy_panic(loc, "a null future in %s", ms >= 0 ? "timeout" : "all or race");
        c->fs[i] = mxy_future_retain(fs[i]);
    }
    c->n = n;
    c->vw = vw;
    c->ms = ms;
    c->tag = tag;
    c->val = val;
    c->loc = loc;
    return mxy_async_spawn(out, c, run, mxy_combine_drop);
}

/* all(fs): each result, in order */
MXY_FN void mxy_all_run(void *a, void *out) {
    mxy_combine *c = (mxy_combine *)a;
    mxy_list *l = c->vw->size ? mxy_list_new(c->vw, c->n) : NULL;
    for (int64_t i = 0; i < c->n; i++) {
        void *r = mxy_future_get(c->fs[i], c->loc);
        if (mxy_future_pass_failure(c->fs[i])) break;
        if (l) mxy_list_push(&l, c->vw, r, 0);
    }
    if (l) memcpy(out, &l, sizeof l); /* all() of Future<void>s gives nothing */
}

MXY_FN mxy_future *mxy_future_all(mxy_future **fs, int64_t n, const mxy_vw *vw, const char *loc) {
    return mxy_combine_start(fs, n, vw, vw->size ? &mxy_vw_list : &mxy_vw_void, mxy_all_run, -1, -1, 0, loc);
}

/* race(fs): the first result; the others are cancelled */
MXY_FN void mxy_race_run(void *a, void *out) {
    mxy_combine *c = (mxy_combine *)a;
    int i = mxy_future_any(c->fs, c->n, 0, c->loc);
    if (i < 0) return;
    if (mxy_future_pass_failure(c->fs[i])) i = -1;
    else if (c->vw->size && __atomic_load_n(&c->fs[i]->state, __ATOMIC_ACQUIRE) == MXY_TASK_DONE)
        mxy_vw_copy(c->vw, out, c->fs[i]->result);
    for (int64_t k = 0; k < c->n; k++)
        if (k != i) mxy_task_cancel(c->fs[k]);
}

MXY_FN mxy_future *mxy_future_race(mxy_future **fs, int64_t n, const mxy_vw *vw, const char *loc) {
    if (n == 0) mxy_panic(loc, "race of no futures: nothing could finish first");
    return mxy_combine_start(fs, n, vw, vw, mxy_race_run, -1, -1, 0, loc);
}

/* f.timeout(ms): f's result as a T?, or null (and f cancelled) once ms milliseconds pass */
MXY_FN void mxy_timeout_run(void *a, void *out) {
    mxy_combine *c = (mxy_combine *)a;
    mxy_future *f = c->fs[0];
    int i = mxy_future_any(c->fs, 1, mxy_now_ms() + (double)c->ms + 0.001, c->loc);
    if (i == 0 && mxy_future_pass_failure(f)) return;
    if (i == 0 && __atomic_load_n(&f->state, __ATOMIC_ACQUIRE) == MXY_TASK_DONE) {
        if (c->tag >= 0) ((char *)out)[c->tag] = 1;
        if (c->vw->size) mxy_vw_copy(c->vw, (char *)out + c->val, f->result);
        return;
    }
    if (i == -1) mxy_task_cancel(f);
}

MXY_FN mxy_future *mxy_future_timeout(mxy_future *f, int64_t ms, const mxy_vw *vw, const mxy_vw *out, int64_t tag, int64_t val,
                                      const char *loc) {
    if (!f) mxy_panic(loc, "timeout on a null future");
    return mxy_combine_start(&f, 1, vw, out, mxy_timeout_run, ms < 0 ? 0 : ms, tag, val, loc);
}
#endif

#ifdef MXY_THREADS
/* f.result(): f's value as Ok, or Err with the panic that failed it (an actor
   message or a spawn block), instead of raising the panic in the awaiter.
   c->tag, c->val and c->ms hold the offsets of the Result's ok, val and err */
MXY_FN void mxy_result_run(void *a, void *out) {
    mxy_combine *c = (mxy_combine *)a;
    mxy_future *f = c->fs[0];
    void *r = mxy_future_get(f, c->loc);
    if (__atomic_load_n(&f->state, __ATOMIC_ACQUIRE) == MXY_TASK_DONE && f->failed) {
        __atomic_store_n(&f->reported, 1, __ATOMIC_RELEASE);
        mxy_buf b = {0};
        mxy_buf_printf(&b, "%s\n  in %s", f->failed, f->what ? f->what : "a task");
        mxy_str e = mxy_str_from_buf(&b);
        memcpy((char *)out + c->ms, &e, sizeof e);
        return;
    }
    if (mxy_cancelled() && __atomic_load_n(&f->state, __ATOMIC_ACQUIRE) != MXY_TASK_DONE) {
        mxy_str e = mxy_str_from("cancelled before it finished");
        memcpy((char *)out + c->ms, &e, sizeof e);
        return;
    }
    ((char *)out)[c->tag] = 1;
    if (c->vw->size) mxy_vw_copy(c->vw, (char *)out + c->val, r);
}

MXY_FN mxy_future *mxy_future_result(mxy_future *f, const mxy_vw *vw, const mxy_vw *out, int64_t ok, int64_t val, int64_t err,
                                     const char *loc) {
    if (!f) mxy_panic(loc, "result() on a null future");
    return mxy_combine_start(&f, 1, vw, out, mxy_result_run, err, ok, val, loc);
}
#endif
