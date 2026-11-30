/* moxy runtime: futures (one thread per async call). The thread owns its
   arguments; handles are reference counted. The last handle joins a finished
   thread or detaches a running one, which then frees the future itself. */
#ifdef MXY_THREADS
/* threads, locks and condition variables: pthreads, or Win32 (a handle from
   _beginthreadex, an SRW lock and a condition variable, both valid when zeroed) */
#ifdef _WIN32
typedef uintptr_t mxy_thread;
typedef struct { void *p; } mxy_lock;
typedef struct { void *p; } mxy_cond;
#define MXY_THREAD_FN unsigned __stdcall
#define MXY_THREAD_END 0

MXY_INLINE void mxy_lock_init(mxy_lock *l) { l->p = NULL; }
MXY_INLINE void mxy_lock_free(mxy_lock *l) { (void)l; }
MXY_INLINE void mxy_lock_take(mxy_lock *l) { AcquireSRWLockExclusive((struct _RTL_SRWLOCK *)l); }
MXY_INLINE void mxy_lock_give(mxy_lock *l) { ReleaseSRWLockExclusive((struct _RTL_SRWLOCK *)l); }
MXY_INLINE void mxy_cond_init(mxy_cond *c) { c->p = NULL; }
MXY_INLINE void mxy_cond_free(mxy_cond *c) { (void)c; }
MXY_INLINE void mxy_cond_wait(mxy_cond *c, mxy_lock *l) {
    SleepConditionVariableSRW((struct _RTL_CONDITION_VARIABLE *)c, (struct _RTL_SRWLOCK *)l, MXY_WIN_INFINITE, 0);
}
MXY_INLINE void mxy_cond_wake_all(mxy_cond *c) { WakeAllConditionVariable((struct _RTL_CONDITION_VARIABLE *)c); }
MXY_INLINE int mxy_thread_start(mxy_thread *t, unsigned(__stdcall *fn)(void *), void *arg) {
    *t = _beginthreadex(NULL, 0, fn, arg, 0, NULL);
    return *t ? 0 : -1;
}
MXY_INLINE mxy_thread mxy_thread_none(void) { return 0; }
MXY_INLINE void mxy_thread_join(mxy_thread t) {
    WaitForSingleObject((void *)t, MXY_WIN_INFINITE);
    CloseHandle((void *)t);
}
MXY_INLINE void mxy_thread_detach(mxy_thread t) { CloseHandle((void *)t); }
#else
typedef pthread_t mxy_thread;
typedef pthread_mutex_t mxy_lock;
typedef pthread_cond_t mxy_cond;
#define MXY_THREAD_FN void *
#define MXY_THREAD_END NULL

MXY_INLINE void mxy_lock_init(mxy_lock *l) { pthread_mutex_init(l, NULL); }
MXY_INLINE void mxy_lock_free(mxy_lock *l) { pthread_mutex_destroy(l); }
MXY_INLINE void mxy_lock_take(mxy_lock *l) { pthread_mutex_lock(l); }
MXY_INLINE void mxy_lock_give(mxy_lock *l) { pthread_mutex_unlock(l); }
MXY_INLINE void mxy_cond_init(mxy_cond *c) { pthread_cond_init(c, NULL); }
MXY_INLINE void mxy_cond_free(mxy_cond *c) { pthread_cond_destroy(c); }
MXY_INLINE void mxy_cond_wait(mxy_cond *c, mxy_lock *l) { pthread_cond_wait(c, l); }
MXY_INLINE void mxy_cond_wake_all(mxy_cond *c) { pthread_cond_broadcast(c); }
MXY_INLINE int mxy_thread_start(mxy_thread *t, void *(*fn)(void *), void *arg) {
    return pthread_create(t, NULL, fn, arg);
}
MXY_INLINE mxy_thread mxy_thread_none(void) { return pthread_self(); }
MXY_INLINE void mxy_thread_join(mxy_thread t) { pthread_join(t, NULL); }
MXY_INLINE void mxy_thread_detach(mxy_thread t) { pthread_detach(t); }
#endif

typedef struct mxy_future {
    int64_t rc;
    mxy_thread thread;
    mxy_lock lock;
    mxy_cond cond;
    int done;
    int orphaned;
    const mxy_vw *vw;
    void *args;
    void (*run)(void *args, void *out);
    void (*drop_args)(void *args);
    char *result;
} mxy_future;

MXY_FN void mxy_future_free(mxy_future *f) {
    if (f->vw->size) mxy_vw_drop(f->vw, f->result);
    mxy_lock_free(&f->lock);
    mxy_cond_free(&f->cond);
    free(f->result);
    free(f);
}

MXY_FN MXY_THREAD_FN mxy_future_main(void *p) {
    mxy_future *f = (mxy_future *)p;
#ifdef _WIN32
    /* room for the fault handler to report a stack overflow on this thread */
    unsigned long guarantee = 1u << 15;
    SetThreadStackGuarantee(&guarantee);
#endif
    f->run(f->args, f->result);
    if (f->drop_args) f->drop_args(f->args);
    free(f->args);
    f->args = NULL;
    mxy_lock_take(&f->lock);
    f->done = 1;
    int orphaned = f->orphaned;
    mxy_cond_wake_all(&f->cond);
    mxy_lock_give(&f->lock);
    if (orphaned) mxy_future_free(f);
    return MXY_THREAD_END;
}

MXY_FN mxy_future *mxy_future_spawn(const mxy_vw *vw, void *args, void (*run)(void *, void *),
                                    void (*drop_args)(void *)) {
    mxy_future *f = (mxy_future *)mxy_zalloc(sizeof(mxy_future));
    f->rc = 1;
    f->vw = vw;
    f->args = args;
    f->run = run;
    f->drop_args = drop_args;
    f->result = (char *)mxy_zalloc(vw->size ? vw->size : 1);
    mxy_lock_init(&f->lock);
    mxy_cond_init(&f->cond);
    if (mxy_thread_start(&f->thread, mxy_future_main, f) != 0) {
        /* no thread available: run inline so the program still makes progress */
        f->orphaned = 0;
        mxy_future_main(f);
        f->thread = mxy_thread_none();
        f->done = 2;
    }
    return f;
}

/* waits for completion; returns a borrowed pointer to the result */
MXY_FN void *mxy_future_await(mxy_future *f, const char *loc) {
    if (!f) mxy_panic(loc, "await on a null future");
    mxy_lock_take(&f->lock);
    while (!f->done) mxy_cond_wait(&f->cond, &f->lock);
    mxy_lock_give(&f->lock);
    return f->result;
}

MXY_INLINE mxy_future *mxy_future_retain(mxy_future *f) {
    if (f) mxy_rc_inc(&f->rc);
    return f;
}

MXY_FN void mxy_future_release(mxy_future *f) {
    if (!f || !mxy_rc_dec(&f->rc)) return;
    mxy_lock_take(&f->lock);
    int done = f->done;
    if (!done) f->orphaned = 1;
    mxy_lock_give(&f->lock);
    if (!done) {
        mxy_thread_detach(f->thread);
        return;
    }
    if (done == 1) mxy_thread_join(f->thread);
    mxy_future_free(f);
}

MXY_FN void mxy_copy_future(void *dst, const void *src) { *(mxy_future **)dst = mxy_future_retain(*(mxy_future *const *)src); }
MXY_FN void mxy_drop_future(void *p) { mxy_future_release(*(mxy_future **)p); }
static const mxy_vw mxy_vw_future __attribute__((unused)) = {sizeof(mxy_future *), mxy_copy_future, mxy_drop_future, mxy_eq_ptr, mxy_hash_ptr, NULL, NULL, "future"};
#else
typedef struct mxy_future mxy_future;
#endif

static const mxy_vw mxy_vw_void __attribute__((unused)) = {0, NULL, NULL, NULL, NULL, NULL, NULL, "void"};
