/* moxy runtime: what std/net needs from the pool to wait on sockets without
   holding a worker. std/net's poller thread (kqueue, epoll or WSAPoll) knows
   which sockets are ready; a task on a fiber registers a flag and its parker
   with it and parks in mxy_io_park until mxy_io_fire, a timeout or its
   cancellation. Code that isn't on a fiber polls its socket directly,
   between mxy_io_block(1) and mxy_io_block(0) so a worker gets a stand-in. */
#ifdef MXY_THREADS
/* the running code can park: it is a task on a fiber */
MXY_FN bool mxy_io_parks(void) { return mxy_on_fiber() != 0; }

MXY_FN void *mxy_io_waker(void) { return mxy_parker_self(); }

/* 1 once *flag is set, 0 after `ms` milliseconds (never when ms < 0), -1 when
   the running task is cancelled */
MXY_FN int mxy_io_park(int *flag, int64_t ms) {
    mxy_parker *p = mxy_parker_self();
    double deadline = ms >= 0 ? mxy_now_ms() + (double)ms : 0;
    int r = 0;
    mxy_block_begin();
    mxy_lock_take(&p->lock);
    for (;;) {
        if (__atomic_load_n(flag, __ATOMIC_ACQUIRE)) {
            r = 1;
            break;
        }
        if (mxy_cancelled()) {
            r = -1;
            break;
        }
        if (ms < 0) {
            mxy_park(p);
            continue;
        }
        double left = deadline - mxy_now_ms();
        if (left <= 0) break;
        mxy_park_ms(p, (int64_t)left + 1);
    }
    mxy_lock_give(&p->lock);
    mxy_block_end();
    return r;
}

/* sleeps the running code for `ms` milliseconds by parking it, so its thread
   runs other work meanwhile; returns early when it is cancelled */
MXY_FN void mxy_io_sleep(int64_t ms) {
    int flag = 0;
    mxy_io_park(&flag, ms < 0 ? 0 : ms);
}

/* sets *flag and wakes the parker that waits for it */
MXY_FN void mxy_io_fire(void *waker, int *flag) {
    mxy_parker *p = (mxy_parker *)waker;
    mxy_lock_take(&p->lock);
    __atomic_store_n(flag, 1, __ATOMIC_RELEASE);
    mxy_park_wake(p);
    mxy_lock_give(&p->lock);
}

MXY_FN void mxy_io_block(bool begin) {
    if (begin) mxy_block_begin();
    else mxy_block_end();
}

MXY_FN void *mxy_io_lock_new(void) {
    mxy_lock *l = (mxy_lock *)mxy_zalloc(sizeof(mxy_lock));
    mxy_lock_init(l);
    return l;
}

MXY_FN void mxy_io_lock(void *l) { mxy_lock_take((mxy_lock *)l); }
MXY_FN void mxy_io_unlock(void *l) { mxy_lock_give((mxy_lock *)l); }

typedef struct {
    void (*fn)(void *);
    void *arg;
} mxy_io_job;

static MXY_THREAD_FN mxy_io_main(void *p) {
    mxy_io_job job = *(mxy_io_job *)p;
    free(p);
    job.fn(job.arg);
    return MXY_THREAD_END;
}

/* runs fn(arg) on a new detached thread; false if it couldn't start */
MXY_FN bool mxy_io_thread(void (*fn)(void *), void *arg) {
    mxy_io_job *job = (mxy_io_job *)mxy_alloc(sizeof(mxy_io_job));
    job->fn = fn;
    job->arg = arg;
    if (mxy_thread_spawn(mxy_io_main, job, (size_t)512 << 10) == 0) return 1;
    free(job);
    return 0;
}

/* the task behind a future has finished, or will never run */
MXY_FN bool mxy_future_done(mxy_future *f) {
    if (!f) return 1;
    int s = __atomic_load_n(&f->state, __ATOMIC_ACQUIRE);
    return s == MXY_TASK_DONE || s == MXY_TASK_SKIPPED;
}
#endif
