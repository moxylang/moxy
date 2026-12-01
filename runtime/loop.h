/* moxy runtime: async functions, which run on the thread that calls them.

   An async call is a task (pool.h) that never enters a queue. Its body
   starts at once, on a context of the calling thread's own (fiber.h): the
   caller's context goes first in that thread's line of contexts ready to
   run, and a spare context begins the body. When the body first waits it
   parks like any task on a fiber, the thread goes on with what is ready,
   which is the caller, and the call returns the Future. A body that never
   waits finishes before the call returns.

   Every context of a thread runs only on that thread, one at a time, and
   switches only where it waits, so code between two waits runs without
   interruption and values need no marking or locks: nothing else can see
   them meanwhile. An async call's Future is bound to its thread (`home`):
   awaiting it elsewhere, or letting it cross into another thread, panics.

   A pool worker already has contexts and a loop; an async call made by a
   task runs on that worker. Any other thread (main, a thread started from
   C) gets a loop the first time it makes an async call: its own stack
   becomes its first context, and its spare contexts run mxy_loop_main,
   which resumes woken contexts and otherwise sleeps until one is woken.
   Code on that thread that waits (an await in main) parks like a task, so
   the thread runs its loop until what it waits for is done.

   Without fibers (-DMXY_NO_FIBERS, tcc, other targets), and while the
   caller holds a lock, the body runs to the end inside the call, and its
   waits sleep the thread; the Future is done when the call returns. */
#ifdef MXY_THREADS
#ifndef _WIN32
#include <fcntl.h>
#endif

/* its address names the running thread */
static MXY_TLS char mxy_thread_tag;

/* async calls started on this thread and not yet finished */
static MXY_TLS int64_t mxy_async_live;

/* runs an async call's body to its end, then wakes whoever awaits it */
MXY_FN void mxy_async_exec(mxy_future *f) {
    mxy_future *outer = mxy_cur_task;
    void *catching = mxy_catching;
    mxy_catching = NULL; /* a panic in an async call is fatal, even one an actor made */
    mxy_cur_task = f;
    __atomic_store_n(&f->runner, mxy_parker_self(), __ATOMIC_SEQ_CST);
#ifdef MXY_GATES
    /* the body allocates on the heap, like a task's: it can outlive the gate
       it was called in (its arguments were copied out by the caller) */
    mxy_gate_state gates = mxy_gate_leave();
#endif
    f->run(f->args, f->result);
#ifdef MXY_GATES
    mxy_gate_resume(gates);
#endif
    mxy_task_drop_args(f);
    mxy_cur_task = outer;
    mxy_catching = catching;
    mxy_lock *l = mxy_task_stripe(f);
    mxy_lock_take(l);
    __atomic_store_n(&f->state, MXY_TASK_DONE, __ATOMIC_RELEASE);
    for (mxy_waiter *w = f->waiters; w; w = w->next) mxy_unpark(w->parker);
    f->waiters = NULL;
    mxy_lock_give(l);
    mxy_async_live--;
    mxy_task_unref(f);
}

#ifdef MXY_FIBERS
/* the loop of a thread outside the pool */
typedef struct mxy_loop {
    mxy_fibers fb; /* first: the wake hook gets the fibers and finds the loop */
    mxy_lock lock;
    mxy_cond cond;
    void (*notify)(void *);
    void *notify_arg;
    int fds[2];    /* a pipe for a host run loop to poll, or -1 */
    int signalled; /* a byte is in the pipe */
    mxy_parker *before; /* the thread's parker until now: a task it runs may still name it as its runner */
} mxy_loop;

static MXY_TLS mxy_loop *mxy_my_loop;

/* work arrived for a loop: wake the thread if it sleeps, and tell its host */
MXY_FN void mxy_loop_wake(mxy_fibers *fb) {
    mxy_loop *l = (mxy_loop *)fb;
    if (__atomic_load_n(&fb->napping, __ATOMIC_SEQ_CST)) {
        mxy_lock_take(&l->lock);
        mxy_cond_wake_all(&l->cond);
        mxy_lock_give(&l->lock);
    }
    if (!__atomic_load_n(&fb->watched, __ATOMIC_SEQ_CST)) return;
    void (*fn)(void *) = __atomic_load_n(&l->notify, __ATOMIC_ACQUIRE);
    if (fn) fn(l->notify_arg);
#ifndef _WIN32
    if (__atomic_load_n(&l->fds[1], __ATOMIC_ACQUIRE) >= 0 && !__atomic_exchange_n(&l->signalled, 1, __ATOMIC_ACQ_REL)) {
        char c = 1;
        ssize_t n = write(l->fds[1], &c, 1);
        (void)n;
    }
#endif
}

/* the next thing for a context of this thread to do: begin a body, or resume a woken context */
MXY_FN int mxy_fiber_turn(mxy_fibers *fb) {
    mxy_future *f = fb->start;
    if (f) {
        fb->start = NULL;
        mxy_async_exec(f);
        return 1;
    }
    return mxy_fiber_resume(fb);
}

/* runs on every spare context of a loop thread; never returns */
MXY_FN void mxy_loop_main(void *arg) {
    mxy_loop *l = (mxy_loop *)arg;
    for (;;) {
        if (mxy_fiber_turn(&l->fb)) continue;
        mxy_lock_take(&l->lock);
        __atomic_store_n(&l->fb.napping, 1, __ATOMIC_SEQ_CST);
        while (!__atomic_load_n(&l->fb.rhead, __ATOMIC_SEQ_CST)) mxy_cond_wait(&l->cond, &l->lock);
        __atomic_store_n(&l->fb.napping, 0, __ATOMIC_SEQ_CST);
        mxy_lock_give(&l->lock);
    }
}

/* this thread's contexts, made on first use; NULL when it can't switch
   (it holds a lock: the lock's owner is the thread's parker, which this
   would replace) */
MXY_FN mxy_fibers *mxy_loop_here(void) {
    if (mxy_self_worker) return &mxy_self_worker->fb;
    if (mxy_my_loop) return &mxy_my_loop->fb;
    if (mxy_my_parker && mxy_my_parker->holds) return NULL;
    mxy_loop *l = (mxy_loop *)mxy_zalloc(sizeof(mxy_loop));
    mxy_lock_init(&l->lock);
    mxy_cond_init(&l->cond);
    l->fds[0] = l->fds[1] = -1;
    l->fb.wake = mxy_loop_wake;
    l->before = mxy_my_parker;
    mxy_fibers_init(&l->fb, mxy_loop_main, l);
    mxy_my_loop = l;
    mxy_leaks_settle = mxy_settle;
    return &l->fb;
}
#endif

MXY_FN mxy_future *mxy_async_spawn(const mxy_vw *vw, void *args, void (*run)(void *, void *), void (*drop_args)(void *)) {
    mxy_pool_locks();
    size_t head = (sizeof(mxy_future) + 15) & ~(size_t)15;
    mxy_future *f = (mxy_future *)mxy_zalloc(head + (vw->size ? vw->size : 1));
    f->refs = 2; /* the handle, and the body until it ends */
    f->handles = 1;
    f->vw = vw;
    f->args = args;
    f->run = run;
    f->drop_args = drop_args;
    f->result = (char *)f + head;
    f->home = &mxy_thread_tag;
    f->state = MXY_TASK_RUNNING;
    mxy_async_live++;
#ifdef MXY_FIBERS
    mxy_fibers *fb = mxy_loop_here();
    if (fb && mxy_on_fiber()) {
        /* the caller resumes first once the body waits; a spare context begins it */
        mxy_ctx *me = fb->cur;
        fb->start = f;
        fb->held++;
        mxy_fiber_queue(me, 1);
        mxy_ctx *s = fb->spares;
        if (s) fb->spares = s->next;
        else s = mxy_ctx_new(fb);
        mxy_fiber_switch(fb, s);
        return f;
    }
#endif
    /* inline: the caller waits for the body, and is cancelled with it */
    f->outer = mxy_cur_task;
    mxy_async_exec(f);
    return f;
}

/* an await on f, which belongs to this thread and isn't done, from code that
   can't switch: nothing else on this thread could finish it */
MXY_FN void mxy_async_stuck(const char *loc) {
    mxy_panic(loc, "await on an unfinished async call while holding a lock; nothing else on this thread can run "
                   "until the lock is released");
}

/* waits until every async call this thread started has ended, or about half
   a second has passed: dropped ones are cancelled and need a turn to unwind */
MXY_FN void mxy_async_settle(void) {
#ifdef MXY_FIBERS
    if (!mxy_my_loop || !mxy_on_fiber()) return;
    double until = mxy_now_ms() + 500;
    mxy_parker *p = mxy_parker_self();
    while (mxy_async_live > 0 && mxy_now_ms() < until) {
        mxy_lock_take(&p->lock);
        mxy_park_ms(p, 1);
        mxy_lock_give(&p->lock);
    }
#endif
}

/* before the leak report: this thread's async calls, then the pool's tasks */
MXY_FN void mxy_settle(void) {
    mxy_async_settle();
    if (__atomic_load_n(&mxy_pool.state, __ATOMIC_ACQUIRE) == 2) mxy_pool_settle();
}

/* Host run loops. A program whose thread is driven by something else (a GUI
   toolkit's main loop) has its async calls run from there: it learns of
   pending work through a pipe (mxy_async_fd) or a callback (mxy_async_notify),
   and calls mxy_async_run on that thread to run what is ready. These are
   exported, so C code linked with the program can call them. */
#if defined(__GNUC__) || defined(__clang__)
#define MXY_API __attribute__((weak, unused))
#else
#define MXY_API
#endif

/* runs the async work ready on this thread, and what it readies in turn up
   to this thread's next turn, then returns. The count of async calls this
   thread started that haven't finished */
MXY_API int mxy_async_run(void) {
#ifdef MXY_FIBERS
    mxy_fibers *fb = mxy_loop_here();
    if (!fb || !mxy_on_fiber()) return (int)mxy_async_live;
    if (mxy_my_loop) {
        mxy_loop *l = mxy_my_loop;
        __atomic_store_n(&l->signalled, 0, __ATOMIC_SEQ_CST);
#ifndef _WIN32
        char drain[64];
        if (l->fds[0] >= 0)
            while (read(l->fds[0], drain, sizeof drain) > 0) {
            }
#endif
    }
    if (__atomic_load_n(&fb->rhead, __ATOMIC_SEQ_CST)) {
        /* last in line: everything woken so far runs first */
        mxy_fiber_queue(fb->cur, 0);
        mxy_fiber_suspend(fb);
    }
#endif
    return (int)mxy_async_live;
}

/* a descriptor that turns readable when async work on this thread is ready
   to run; mxy_async_run empties it. -1 on Windows and without fibers */
MXY_API int mxy_async_fd(void) {
#if defined(MXY_FIBERS) && !defined(_WIN32)
    if (!mxy_loop_here() || !mxy_my_loop) return -1;
    mxy_loop *l = mxy_my_loop;
    if (l->fds[0] < 0) {
        int fds[2];
        if (pipe(fds) != 0) return -1;
        for (int i = 0; i < 2; i++) {
            fcntl(fds[i], F_SETFL, fcntl(fds[i], F_GETFL) | O_NONBLOCK);
            fcntl(fds[i], F_SETFD, FD_CLOEXEC);
        }
        l->fds[0] = fds[0];
        __atomic_store_n(&l->fds[1], fds[1], __ATOMIC_RELEASE);
        __atomic_store_n(&l->fb.watched, 1, __ATOMIC_SEQ_CST);
        if (__atomic_load_n(&l->fb.rhead, __ATOMIC_SEQ_CST)) mxy_loop_wake(&l->fb);
    }
    return l->fds[0];
#else
    return -1;
#endif
}

/* fn(arg) is called whenever async work on this thread becomes ready, from
   whichever thread readied it, often with runtime locks held: it should only
   arrange for mxy_async_run to be called on this thread soon */
MXY_API void mxy_async_notify(void (*fn)(void *), void *arg) {
#ifdef MXY_FIBERS
    if (!mxy_loop_here() || !mxy_my_loop) return;
    mxy_loop *l = mxy_my_loop;
    l->notify_arg = arg;
    __atomic_store_n(&l->notify, fn, __ATOMIC_RELEASE);
    __atomic_store_n(&l->fb.watched, fn != NULL || l->fds[0] >= 0, __ATOMIC_SEQ_CST);
    if (fn && __atomic_load_n(&l->fb.rhead, __ATOMIC_SEQ_CST)) fn(arg);
#else
    (void)fn;
    (void)arg;
#endif
}
#endif
