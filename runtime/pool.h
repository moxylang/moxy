/* moxy runtime: the task pool behind Future.

   A Future<T> call is a task. Tasks run on a pool of worker threads, one per
   CPU or MOXY_THREADS of them, started by the first call. Each worker keeps a
   deque of the tasks it spawned (Chase-Lev): it pops the newest, idle workers
   steal the oldest. Calls from threads outside the pool go to a shared queue.

   `await` on a task nobody has started runs it right there. On a task that is
   running elsewhere the thread sleeps, and a sleeping worker hands its place
   to a stand-in (a parked spare, or a new thread), so tasks that await tasks
   never run out of threads however deep they nest. Workers beyond the pool's
   size park as spares once there is nothing to run.

   On targets with fibers (fiber.h) a waiting task parks its fiber instead,
   so its worker goes on with other tasks and no stand-in is needed.

   Dropping the last Future handle cancels the task: one that hasn't started
   never runs, and in one that is running cancelled() turns true and blocking
   awaits and channel operations return early.

   An async call (loop.h) is a task too, with `home` set: it never enters a
   queue, runs on the thread that called it, and only that thread may use it. */
#ifdef MXY_THREADS
typedef struct mxy_future mxy_future;

enum { MXY_TASK_QUEUED, MXY_TASK_RUNNING, MXY_TASK_DONE, MXY_TASK_SKIPPED };

typedef struct mxy_waiter {
    mxy_parker *parker;
    struct mxy_waiter *next;
} mxy_waiter;

struct mxy_future {
    int64_t refs;        /* the handles, plus one for the queue entry */
    int64_t handles;     /* Future values; dropping the last one cancels */
    int state;
    int cancel;
    mxy_parker *runner;  /* the thread running it, woken by a cancel */
    mxy_future *outer;   /* the task whose await is running this one in place */
    mxy_waiter *waiters; /* threads asleep in await, under the task's stripe lock */
    const mxy_vw *vw;
    void *args;
    void (*run)(void *args, void *out);
    void (*drop_args)(void *args);
    char *result;
    const void *home;    /* an async call: the thread it belongs to (loop.h); NULL for a pool task */
    struct mxy_mbox *mbox; /* an actor message: the mailbox it was sent to (actor.h); never cancelled */
    mxy_future *mnext;   /* the next message in that mailbox */
    const char *what;    /* what failed, for reports: "actor Counter's get()", "a spawn block" */
    const char *sent;    /* where a message was sent or a block spawned */
    char *failed;        /* a caught panic's text and place (catch.h), set before DONE */
    int catches;         /* runs inside a panic boundary: a spawn block */
    int reported;        /* the failure was raised in an awaiter or printed */
    int packed;          /* args live in the same block as the task (an actor message) */
};

/* Chase-Lev deque. Older rings stay alive: a thief may still be reading one */
typedef struct mxy_ring {
    int64_t cap;
    struct mxy_ring *prev;
    mxy_future *slot[];
} mxy_ring;

typedef struct {
    int64_t top;
    int64_t bottom;
    mxy_ring *ring;
} mxy_deque;

#define MXY_STEAL_RETRY ((mxy_future *)1)

MXY_FN char *mxy_caught_run(void (*run)(void *, void *), void *args, void *out);
MXY_FN MXY_NORETURN void mxy_repanic(const char *failed, const char *what, const char *loc);

MXY_FN mxy_ring *mxy_ring_new(int64_t cap, mxy_ring *prev) {
    mxy_ring *r = (mxy_ring *)mxy_zalloc(sizeof(mxy_ring) + (size_t)cap * sizeof(mxy_future *));
    r->cap = cap;
    r->prev = prev;
    return r;
}

MXY_FN void mxy_deque_push(mxy_deque *d, mxy_future *f) {
    int64_t b = __atomic_load_n(&d->bottom, __ATOMIC_RELAXED);
    int64_t t = __atomic_load_n(&d->top, __ATOMIC_ACQUIRE);
    mxy_ring *r = __atomic_load_n(&d->ring, __ATOMIC_RELAXED);
    if (b - t >= r->cap) {
        mxy_ring *g = mxy_ring_new(r->cap * 2, r);
        for (int64_t i = t; i < b; i++)
            __atomic_store_n(&g->slot[i & (g->cap - 1)], __atomic_load_n(&r->slot[i & (r->cap - 1)], __ATOMIC_RELAXED),
                             __ATOMIC_RELAXED);
        __atomic_store_n(&d->ring, g, __ATOMIC_RELEASE);
        r = g;
    }
    __atomic_store_n(&r->slot[b & (r->cap - 1)], f, __ATOMIC_RELAXED);
    __atomic_store_n(&d->bottom, b + 1, __ATOMIC_SEQ_CST);
}

MXY_FN mxy_future *mxy_deque_pop(mxy_deque *d) {
    int64_t b = __atomic_load_n(&d->bottom, __ATOMIC_RELAXED) - 1;
    mxy_ring *r = __atomic_load_n(&d->ring, __ATOMIC_RELAXED);
    __atomic_store_n(&d->bottom, b, __ATOMIC_SEQ_CST);
    int64_t t = __atomic_load_n(&d->top, __ATOMIC_SEQ_CST);
    if (t > b) {
        __atomic_store_n(&d->bottom, b + 1, __ATOMIC_SEQ_CST);
        return NULL;
    }
    mxy_future *f = __atomic_load_n(&r->slot[b & (r->cap - 1)], __ATOMIC_RELAXED);
    if (t == b) {
        if (!__atomic_compare_exchange_n(&d->top, &t, t + 1, 0, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED)) f = NULL;
        __atomic_store_n(&d->bottom, b + 1, __ATOMIC_SEQ_CST);
    }
    return f;
}

MXY_FN mxy_future *mxy_deque_steal(mxy_deque *d) {
    int64_t t = __atomic_load_n(&d->top, __ATOMIC_SEQ_CST);
    int64_t b = __atomic_load_n(&d->bottom, __ATOMIC_SEQ_CST);
    if (t >= b) return NULL;
    mxy_ring *r = __atomic_load_n(&d->ring, __ATOMIC_ACQUIRE);
    mxy_future *f = __atomic_load_n(&r->slot[t & (r->cap - 1)], __ATOMIC_RELAXED);
    if (!__atomic_compare_exchange_n(&d->top, &t, t + 1, 0, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED)) return MXY_STEAL_RETRY;
    return f;
}

MXY_INLINE int mxy_deque_busy(mxy_deque *d) {
    return __atomic_load_n(&d->bottom, __ATOMIC_SEQ_CST) > __atomic_load_n(&d->top, __ATOMIC_SEQ_CST);
}

#define MXY_MAX_WORKERS 4096
#define MXY_STRIPES 64
#define MXY_WORKER_STACK ((size_t)8 << 20)

typedef struct mxy_worker {
    mxy_deque dq;
    mxy_parker *parker;
    uint32_t seed;
#ifdef MXY_FIBERS
    mxy_fibers fb;
#endif
} mxy_worker;

static struct {
    int state;           /* 0 not started, 1 starting, 2 running */
    int target;          /* workers that should be runnable at once */
    int count;           /* slots taken in workers[] */
    int active;          /* workers neither asleep in a blocking call nor parked as spares */
    int sleepers;        /* workers waiting for tasks */
    int spares, calls;   /* parked spares, and wakeups owed to them */
    int64_t live;        /* tasks submitted and not yet through mxy_task_exec */
    mxy_lock lock;
    mxy_cond idle;
    mxy_cond spare;
    mxy_lock qlock;      /* the shared queue, for tasks from outside the pool */
    mxy_future **queue;
    int64_t qhead, qlen, qcap, qcount;
    int striped;         /* the stripe locks: 0 not made, 1 being made, 2 ready */
    mxy_lock stripes[MXY_STRIPES];
    mxy_worker *workers[MXY_MAX_WORKERS];
} mxy_pool;

/* the locks every Future uses, made once: async calls need them before (or
   without) the pool */
MXY_FN void mxy_pool_locks(void) {
    if (__atomic_load_n(&mxy_pool.striped, __ATOMIC_ACQUIRE) == 2) return;
    int s = 0;
    if (__atomic_compare_exchange_n(&mxy_pool.striped, &s, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        for (int i = 0; i < MXY_STRIPES; i++) mxy_lock_init(&mxy_pool.stripes[i]);
        __atomic_store_n(&mxy_pool.striped, 2, __ATOMIC_RELEASE);
        return;
    }
    while (__atomic_load_n(&mxy_pool.striped, __ATOMIC_ACQUIRE) != 2) mxy_yield();
}

static MXY_TLS mxy_worker *mxy_self_worker;

MXY_INLINE mxy_lock *mxy_task_stripe(mxy_future *f) {
    return &mxy_pool.stripes[((uintptr_t)f >> 6) % MXY_STRIPES];
}

MXY_INLINE int mxy_pool_count(void) {
    int n = __atomic_load_n(&mxy_pool.count, __ATOMIC_ACQUIRE);
    return n < MXY_MAX_WORKERS ? n : MXY_MAX_WORKERS;
}

MXY_FN void mxy_queue_push(mxy_future *f) {
    mxy_lock_take(&mxy_pool.qlock);
    if (mxy_pool.qlen == mxy_pool.qcap) {
        int64_t cap = mxy_pool.qcap ? mxy_pool.qcap * 2 : 64;
        mxy_future **q = (mxy_future **)mxy_alloc((size_t)cap * sizeof(mxy_future *));
        for (int64_t i = 0; i < mxy_pool.qlen; i++) q[i] = mxy_pool.queue[(mxy_pool.qhead + i) % mxy_pool.qcap];
        free(mxy_pool.queue);
        mxy_pool.queue = q;
        mxy_pool.qcap = cap;
        mxy_pool.qhead = 0;
    }
    mxy_pool.queue[(mxy_pool.qhead + mxy_pool.qlen) % mxy_pool.qcap] = f;
    mxy_pool.qlen++;
    __atomic_store_n(&mxy_pool.qcount, mxy_pool.qlen, __ATOMIC_SEQ_CST);
    mxy_lock_give(&mxy_pool.qlock);
}

MXY_FN mxy_future *mxy_queue_pop(void) {
    if (!__atomic_load_n(&mxy_pool.qcount, __ATOMIC_SEQ_CST)) return NULL;
    mxy_future *f = NULL;
    mxy_lock_take(&mxy_pool.qlock);
    if (mxy_pool.qlen) {
        f = mxy_pool.queue[mxy_pool.qhead];
        mxy_pool.qhead = (mxy_pool.qhead + 1) % mxy_pool.qcap;
        mxy_pool.qlen--;
        __atomic_store_n(&mxy_pool.qcount, mxy_pool.qlen, __ATOMIC_SEQ_CST);
    }
    mxy_lock_give(&mxy_pool.qlock);
    return f;
}

/* the task running on this thread was cancelled. A task that an await runs in
   place counts as cancelled with the task awaiting it, as long as that await
   holds its only handle: nobody else is waiting for its result */
MXY_FN bool mxy_cancelled(void) {
    for (mxy_future *t = mxy_cur_task; t; t = t->outer) {
        if (__atomic_load_n(&t->cancel, __ATOMIC_SEQ_CST)) return 1;
        if (__atomic_load_n(&t->handles, __ATOMIC_ACQUIRE) > 1) return 0;
    }
    return 0;
}

MXY_FN void mxy_task_unref(mxy_future *f) {
    if (__atomic_sub_fetch(&f->refs, 1, __ATOMIC_ACQ_REL)) return;
    if (__atomic_load_n(&f->state, __ATOMIC_ACQUIRE) == MXY_TASK_DONE && f->vw->size) mxy_vw_drop(f->vw, f->result);
    free(f->failed);
    /* a message keeps its actor's memory while anyone holds it (actor.h) */
    if (f->mbox) mxy_obj_weak_release((char *)f->mbox - sizeof(mxy_obj));
    free(f);
}

/* a caught panic nobody will await (a cast, a dropped call or spawn): printed once */
MXY_FN void mxy_task_report(mxy_future *f) {
    if (!f->failed || __atomic_exchange_n(&f->reported, 1, __ATOMIC_ACQ_REL)) return;
    fflush(stdout);
    fprintf(stderr, "panic: %s\n  in %s%s%s; %s\n", f->failed, f->what ? f->what : "a task", f->sent ? " sent at " : "",
            f->sent ? f->sent : "", f->mbox ? "the actor goes on with its next message" : "nothing awaited it");
}

/* the work is over (done, or failed with a caught panic): wakes whoever awaits it */
MXY_FN void mxy_task_finish(mxy_future *f, char *failed) {
    f->failed = failed;
    mxy_lock *l = mxy_task_stripe(f);
    mxy_lock_take(l);
    __atomic_store_n(&f->state, MXY_TASK_DONE, __ATOMIC_RELEASE);
    for (mxy_waiter *w = f->waiters; w; w = w->next) mxy_unpark(w->parker);
    f->waiters = NULL;
    mxy_lock_give(l);
    if (failed && __atomic_load_n(&f->handles, __ATOMIC_ACQUIRE) == 0) mxy_task_report(f);
}

MXY_FN void mxy_task_drop_args(mxy_future *f) {
    if (f->drop_args) f->drop_args(f->args);
    if (!f->packed) free(f->args);
    f->args = NULL;
}

/* runs a task this thread has claimed, then wakes whoever awaits it */
MXY_FN void mxy_task_run(mxy_future *f) {
    mxy_future *outer = mxy_cur_task;
    f->outer = outer;
    mxy_cur_task = f;
    /* a task run in place by an await inside a boundary has none of its own:
       a panic there is fatal, as in any task */
    void *catching = mxy_catching;
    mxy_catching = NULL;
    __atomic_store_n(&f->runner, mxy_parker_self(), __ATOMIC_SEQ_CST);
#ifdef MXY_GATES
    /* a task allocates on the heap, even run in place by an await inside a gate */
    mxy_gate_state gates = mxy_gate_leave();
#endif
    char *failed = NULL;
    if (f->catches) failed = mxy_caught_run(f->run, f->args, f->result);
    else f->run(f->args, f->result);
#ifdef MXY_GATES
    mxy_gate_resume(gates);
#endif
    /* the result is read by whoever awaits it, on any thread */
    if (f->vw->size && !failed) mxy_vw_share_as(f->vw, f->result, "returned from a future");
    if (mxy_ndirty) mxy_globals_share();
    mxy_task_drop_args(f);
    mxy_cur_task = outer;
    mxy_catching = catching;
    /* waiters unlink themselves under the stripe lock before they return, so
       their nodes stay valid while it is held */
    mxy_task_finish(f, failed);
}

MXY_FN void mxy_actor_drain(struct mxy_mbox *mb);

/* a queue entry: run it unless an awaiter took it or it was cancelled. An
   entry with the low bit set is an actor's mailbox with messages waiting */
MXY_FN void mxy_task_exec(mxy_future *f) {
    if ((uintptr_t)f & 1) {
        mxy_actor_drain((struct mxy_mbox *)((uintptr_t)f & ~(uintptr_t)1));
#ifdef MXY_CYCLES
        mxy_cycles_collect();
#endif
        __atomic_fetch_sub(&mxy_pool.live, 1, __ATOMIC_ACQ_REL);
        return;
    }
    int s = MXY_TASK_QUEUED;
    if (__atomic_compare_exchange_n(&f->state, &s, MXY_TASK_RUNNING, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        mxy_task_run(f);
    mxy_task_unref(f);
#ifdef MXY_CYCLES
    /* this thread's garbage cycles, before the leak report can count the task done */
    mxy_cycles_collect();
#endif
    __atomic_fetch_sub(&mxy_pool.live, 1, __ATOMIC_ACQ_REL);
}

/* before the leak report: up to half a second for running tasks to end */
MXY_FN void mxy_pool_settle(void) {
    double until = mxy_now_ms() + 500;
    mxy_lock l;
    mxy_cond c;
    mxy_lock_init(&l);
    mxy_cond_init(&c);
    mxy_lock_take(&l);
    while (__atomic_load_n(&mxy_pool.live, __ATOMIC_ACQUIRE) > 0 && mxy_now_ms() < until) mxy_cond_wait_ms(&c, &l, 1);
    mxy_lock_give(&l);
    mxy_lock_free(&l);
}

MXY_FN void mxy_task_cancel(mxy_future *f) {
    if (f->mbox) return; /* a message is always handled: the actor may change its state in it */
    __atomic_store_n(&f->cancel, 1, __ATOMIC_SEQ_CST);
    int s = MXY_TASK_QUEUED;
    if (__atomic_compare_exchange_n(&f->state, &s, MXY_TASK_SKIPPED, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        mxy_task_drop_args(f);
        /* race() and timeout() wait on tasks without claiming them */
        mxy_lock *l = mxy_task_stripe(f);
        mxy_lock_take(l);
        for (mxy_waiter *w = f->waiters; w; w = w->next) mxy_unpark(w->parker);
        f->waiters = NULL;
        mxy_lock_give(l);
        return;
    }
    if (s != MXY_TASK_RUNNING) return;
    mxy_parker *p = __atomic_load_n(&f->runner, __ATOMIC_SEQ_CST);
    if (p) mxy_unpark(p);
}

static MXY_THREAD_FN mxy_worker_main(void *arg);
MXY_FN void mxy_settle(void);
#ifdef MXY_FIBERS
MXY_FN int mxy_fiber_turn(mxy_fibers *fb);
#endif

MXY_FN int mxy_worker_add(void) {
    int i = __atomic_fetch_add(&mxy_pool.count, 1, __ATOMIC_ACQ_REL);
    if (i >= MXY_MAX_WORKERS) {
        __atomic_fetch_sub(&mxy_pool.count, 1, __ATOMIC_ACQ_REL);
        return -1;
    }
    mxy_worker *w = (mxy_worker *)mxy_zalloc(sizeof(mxy_worker));
    w->dq.ring = mxy_ring_new(64, NULL);
    w->parker = mxy_parker_new();
    w->seed = (uint32_t)i * 2654435761u + 1u;
    __atomic_store_n(&mxy_pool.workers[i], w, __ATOMIC_RELEASE);
    return mxy_thread_spawn(mxy_worker_main, w, MXY_WORKER_STACK) == 0 ? 0 : -1;
}

MXY_FN void mxy_pool_start(void) {
    if (__atomic_load_n(&mxy_pool.state, __ATOMIC_ACQUIRE) == 2) return;
    int s = 0;
    if (!__atomic_compare_exchange_n(&mxy_pool.state, &s, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        while (__atomic_load_n(&mxy_pool.state, __ATOMIC_ACQUIRE) != 2) mxy_yield();
        return;
    }
    const char *env = getenv("MOXY_THREADS");
    int n = env ? atoi(env) : 0;
    if (n <= 0) n = mxy_cpu_count();
    if (n <= 0) n = 1;
    if (n > MXY_MAX_WORKERS / 2) n = MXY_MAX_WORKERS / 2;
    mxy_pool.target = n;
    mxy_lock_init(&mxy_pool.lock);
    mxy_lock_init(&mxy_pool.qlock);
    mxy_cond_init(&mxy_pool.idle);
    mxy_cond_init(&mxy_pool.spare);
    mxy_pool_locks();
    __atomic_store_n(&mxy_pool.active, n, __ATOMIC_SEQ_CST);
    for (int i = 0; i < n; i++)
        if (mxy_worker_add() != 0) __atomic_fetch_sub(&mxy_pool.active, 1, __ATOMIC_SEQ_CST);
    mxy_leaks_settle = mxy_settle;
    __atomic_store_n(&mxy_pool.state, 2, __ATOMIC_RELEASE);
}

MXY_FN mxy_future *mxy_steal_any(mxy_worker *self) {
    for (int round = 0; round < 4; round++) {
        int n = mxy_pool_count(), retry = 0;
        self->seed = self->seed * 1103515245u + 12345u;
        uint32_t start = self->seed >> 8;
        for (int k = 0; k < n; k++) {
            mxy_worker *v = __atomic_load_n(&mxy_pool.workers[(start + (uint32_t)k) % (uint32_t)n], __ATOMIC_ACQUIRE);
            if (!v || v == self) continue;
            mxy_future *f = mxy_deque_steal(&v->dq);
            if (f == MXY_STEAL_RETRY) retry = 1;
            else if (f) return f;
        }
        if (!retry) break;
    }
    return NULL;
}

MXY_FN int mxy_pool_has_work(void) {
    if (__atomic_load_n(&mxy_pool.qcount, __ATOMIC_SEQ_CST)) return 1;
#ifdef MXY_FIBERS
    if (mxy_self_worker && __atomic_load_n(&mxy_self_worker->fb.rhead, __ATOMIC_SEQ_CST)) return 1;
#endif
    int n = mxy_pool_count();
    for (int i = 0; i < n; i++) {
        mxy_worker *v = __atomic_load_n(&mxy_pool.workers[i], __ATOMIC_ACQUIRE);
        if (v && mxy_deque_busy(&v->dq)) return 1;
    }
    return 0;
}

/* nothing to run: sleep until a task arrives, or park as a spare when
   blocked workers' stand-ins have made the pool larger than it should be.
   A worker holding parked fibers stays, since only it can resume them */
MXY_FN void mxy_worker_idle(mxy_worker *w) {
    int held = 0;
#ifdef MXY_FIBERS
    held = w->fb.held;
#else
    (void)w;
#endif
    mxy_lock_take(&mxy_pool.lock);
    if (!held && __atomic_load_n(&mxy_pool.active, __ATOMIC_SEQ_CST) > mxy_pool.target) {
        __atomic_fetch_sub(&mxy_pool.active, 1, __ATOMIC_SEQ_CST);
        mxy_pool.spares++;
        while (!mxy_pool.calls) mxy_cond_wait(&mxy_pool.spare, &mxy_pool.lock);
        mxy_pool.calls--;
        mxy_pool.spares--;
        mxy_lock_give(&mxy_pool.lock);
        return;
    }
    __atomic_fetch_add(&mxy_pool.sleepers, 1, __ATOMIC_SEQ_CST);
#ifdef MXY_FIBERS
    __atomic_store_n(&w->fb.napping, 1, __ATOMIC_SEQ_CST);
#endif
    if (!mxy_pool_has_work()) mxy_cond_wait(&mxy_pool.idle, &mxy_pool.lock);
#ifdef MXY_FIBERS
    __atomic_store_n(&w->fb.napping, 0, __ATOMIC_SEQ_CST);
#endif
    __atomic_fetch_sub(&mxy_pool.sleepers, 1, __ATOMIC_SEQ_CST);
    mxy_lock_give(&mxy_pool.lock);
}

/* a fiber woke on a worker that may be asleep */
MXY_FN void mxy_pool_nudge(void) {
    mxy_lock_take(&mxy_pool.lock);
    mxy_cond_wake_all(&mxy_pool.idle);
    mxy_lock_give(&mxy_pool.lock);
}

/* runs on every context of the worker; never returns */
MXY_FN void mxy_worker_loop(void *arg) {
    mxy_worker *w = (mxy_worker *)arg;
    for (;;) {
#ifdef MXY_FIBERS
        if (mxy_fiber_turn(&w->fb)) continue;
#endif
        mxy_future *f = mxy_deque_pop(&w->dq);
        if (!f) f = mxy_queue_pop();
        if (!f) f = mxy_steal_any(w);
        if (f) mxy_task_exec(f);
        else mxy_worker_idle(w);
    }
}

static MXY_THREAD_FN mxy_worker_main(void *arg) {
    mxy_worker *w = (mxy_worker *)arg;
#ifdef _WIN32
    /* room for the fault handler to report a stack overflow on this thread */
    unsigned long guarantee = 1u << 15;
    SetThreadStackGuarantee(&guarantee);
#endif
    mxy_self_worker = w;
    mxy_my_parker = w->parker;
#ifdef MXY_FIBERS
    mxy_fibers_init(&w->fb, mxy_worker_loop, w);
#endif
    mxy_worker_loop(w);
    return MXY_THREAD_END;
}

/* a worker about to sleep in a blocking call gives its place to a stand-in */
MXY_FN void mxy_block_begin(void) {
    if (!mxy_self_worker || mxy_on_fiber()) return;
    if (__atomic_sub_fetch(&mxy_pool.active, 1, __ATOMIC_SEQ_CST) >= mxy_pool.target) return;
    __atomic_fetch_add(&mxy_pool.active, 1, __ATOMIC_SEQ_CST);
    mxy_lock_take(&mxy_pool.lock);
    if (mxy_pool.spares > mxy_pool.calls) {
        mxy_pool.calls++;
        mxy_cond_wake_one(&mxy_pool.spare);
        mxy_lock_give(&mxy_pool.lock);
        return;
    }
    mxy_lock_give(&mxy_pool.lock);
    if (mxy_worker_add() != 0) __atomic_fetch_sub(&mxy_pool.active, 1, __ATOMIC_SEQ_CST);
}

MXY_INLINE void mxy_block_end(void) {
    if (mxy_self_worker && !mxy_on_fiber()) __atomic_fetch_add(&mxy_pool.active, 1, __ATOMIC_SEQ_CST);
}

/* an entry to run after what is queued already: the shared queue, which every
   worker reaches only when its own deque is empty */
MXY_FN void mxy_pool_submit_last(mxy_future *f) {
    __atomic_fetch_add(&mxy_pool.live, 1, __ATOMIC_ACQ_REL);
    mxy_queue_push(f);
    if (__atomic_load_n(&mxy_pool.sleepers, __ATOMIC_SEQ_CST)) {
        mxy_lock_take(&mxy_pool.lock);
        mxy_cond_wake_one(&mxy_pool.idle);
        mxy_lock_give(&mxy_pool.lock);
    }
}

MXY_FN void mxy_pool_submit(mxy_future *f) {
    __atomic_fetch_add(&mxy_pool.live, 1, __ATOMIC_ACQ_REL);
    mxy_worker *w = mxy_self_worker;
    if (w) mxy_deque_push(&w->dq, f);
    else mxy_queue_push(f);
    if (__atomic_load_n(&mxy_pool.sleepers, __ATOMIC_SEQ_CST)) {
        mxy_lock_take(&mxy_pool.lock);
        mxy_cond_wake_one(&mxy_pool.idle);
        mxy_lock_give(&mxy_pool.lock);
    }
}
#else
MXY_INLINE bool mxy_cancelled(void) { return 0; }
#endif
