/* moxy runtime: parallel loops and spawn.

   `parallel for i in lo..hi { ... }` and `xs.par_map(f)` split their range
   into chunks, about 32 per worker. The calling thread runs the first
   chunk itself and times it: when the rest would take less than about 50
   microseconds it simply carries on alone, since waking workers costs more
   than that. Otherwise helper tasks join it on the pool, and every thread
   claims the next chunk with one atomic add until none are left, so uneven
   chunks balance themselves. The caller waits until every claimed chunk is
   done; it parks like an await, so a caller on the pool lends its worker
   meanwhile.

   Each chunk runs inside a panic boundary (catch.h). The first panic stops
   the loop (chunks not started are skipped) and is raised again in the
   caller once the running ones end, with the loop's place. A cancelled
   caller stops the loop the same way, and cancels the helpers, so
   cancelled() turns true in chunks that are running.

   Chunks allocate on the heap even when the loop is inside a gate: the
   loop's writes outlive the chunks.

   `spawn { ... }` is a task (pool.h) whose body is a closure, run inside a
   boundary: its panic fails the Future, and await raises it again. */
#if defined(MXY_THREADS)
#define MXY_PAR_HELPERS 64
typedef struct mxy_par mxy_par;
typedef struct mxy_par_span mxy_par_span;
struct mxy_par_span {
    mxy_par *p;
    int64_t lo;
    int64_t hi;
};
struct mxy_par {
    int64_t lo;
    int64_t n;
    int64_t chunk;
    int64_t nchunks;
    int64_t next;
    int64_t finished;
    int64_t refs;
    int stop;
    char *failed;
    mxy_parker *waiter;
    void (*body)(mxy_par *, int64_t, int64_t);
    mxy_fn *fn;
    const char *in;
    char *out;
    size_t isz;
    size_t osz;
    void (*elem)(mxy_fn *, const void *, void *);
};
MXY_FN void mxy_par_unref(mxy_par *p) {
    if (__atomic_sub_fetch((&p->refs), 1, __ATOMIC_ACQ_REL) == 0) {
        free(p->failed);
        free(p);
    }
}

MXY_FN void mxy_par_span_run(void *a, void *out) {
    ((void)out);
    mxy_par_span *s = ((mxy_par_span *)a);
    (s->p->body)(s->p, s->lo, s->hi);
}

MXY_FN void mxy_par_work(mxy_par *p, int caller) {
    for (; ; ) {
        if ((caller && (!__atomic_load_n((&p->stop), __ATOMIC_ACQUIRE))) && mxy_cancelled())
            __atomic_store_n((&p->stop), 1, __ATOMIC_RELEASE);
        int64_t k = __atomic_fetch_add((&p->next), 1, __ATOMIC_ACQ_REL);
        if (k >= p->nchunks) return;
        if (!__atomic_load_n((&p->stop), __ATOMIC_ACQUIRE)) {
            mxy_par_span s = {p, (p->lo + (k * p->chunk)), (p->lo + ((k + 1) * p->chunk))};
            if (s.hi > (p->lo + p->n)) (s.hi = (p->lo + p->n));
            char *failed = mxy_caught_run(mxy_par_span_run, (&s), NULL);
            if (failed) {
                char *none = NULL;
                if (!__atomic_compare_exchange_n((&p->failed), (&none), failed, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) free(failed);
                __atomic_store_n((&p->stop), 1, __ATOMIC_RELEASE);
            }
        }
        if (__atomic_add_fetch((&p->finished), 1, __ATOMIC_ACQ_REL) == p->nchunks) mxy_unpark(p->waiter);
    }
}

MXY_FN void mxy_par_help(void *a, void *out) {
    ((void)out);
    mxy_par_work((*((mxy_par **)a)), 0);
}

MXY_FN void mxy_par_help_drop(void *a) {
    mxy_par_unref((*((mxy_par **)a)));
}

MXY_FN char *mxy_par_run(mxy_par *p) {
    if (p->n <= 0) {
        free(p);
        return NULL;
    }
    mxy_pool_start();
    int workers = mxy_pool.target;
    int64_t want = (((int64_t)workers) * 32);
    (p->nchunks = ((p->n < want) ? p->n : want));
    (p->chunk = (((p->n + p->nchunks) - 1) / p->nchunks));
    (p->nchunks = (((p->n + p->chunk) - 1) / p->chunk));
    (p->refs = 1);
    (p->waiter = mxy_parker_self());
#ifdef MXY_GATES
    mxy_gate_state gates = mxy_gate_leave();
#endif
    mxy_future *helpers[MXY_PAR_HELPERS];
    int nh = 0;
    double t0 = mxy_now_ms();
    int64_t k = __atomic_fetch_add((&p->next), 1, __ATOMIC_ACQ_REL);
    mxy_par_span s = {p, p->lo, (((p->lo + p->chunk) < (p->lo + p->n)) ? (p->lo + p->chunk) : (p->lo + p->n))};
    char *failed = mxy_caught_run(mxy_par_span_run, (&s), NULL);
    ((void)k);
    if (failed) {
        (p->failed = failed);
        (p->stop = 1);
    }
    __atomic_add_fetch((&p->finished), 1, __ATOMIC_ACQ_REL);
    double rest = ((mxy_now_ms() - t0) * ((double)(p->nchunks - 1)));
    if ((((!p->stop) && (p->nchunks > 1)) && (workers > 1)) && (rest > 0.05)) {
        int64_t h = (((p->nchunks - 1) < workers) ? (p->nchunks - 1) : workers);
        if (h > MXY_PAR_HELPERS) (h = MXY_PAR_HELPERS);
        for (; nh < h; (nh++)) {
            mxy_par **a = ((mxy_par **)mxy_alloc(sizeof((*a))));
            ((*a) = p);
            __atomic_fetch_add((&p->refs), 1, __ATOMIC_ACQ_REL);
            (helpers[nh] = mxy_future_spawn((&mxy_vw_void), a, mxy_par_help, mxy_par_help_drop));
        }
    }
    mxy_par_work(p, 1);
    if (__atomic_load_n((&p->stop), __ATOMIC_ACQUIRE) && mxy_cancelled())
        for (int i = 0; i < nh; (i++)) mxy_task_cancel(helpers[i]);
    mxy_parker *me = p->waiter;
    if (__atomic_load_n((&p->finished), __ATOMIC_ACQUIRE) < p->nchunks) {
        mxy_block_begin();
        mxy_lock_take((&me->lock));
        while (__atomic_load_n((&p->finished), __ATOMIC_ACQUIRE) < p->nchunks) {
            mxy_park(me);
        }
        mxy_lock_give((&me->lock));
        mxy_block_end();
    }
#ifdef MXY_GATES
    mxy_gate_resume(gates);
#endif
    for (int i = 0; i < nh; (i++)) mxy_future_release(helpers[i]);
    char *msg = __atomic_exchange_n((&p->failed), NULL, __ATOMIC_ACQ_REL);
    mxy_par_unref(p);
    return msg;
}

MXY_FN void mxy_par_raise(char *msg, const char *what, const char *loc) {
    if (!msg) return;
    char text[1024];
    snprintf(text, sizeof(text), "%s", msg);
    free(msg);
    mxy_repanic(text, what, loc);
}

MXY_FN void mxy_par_for_body(mxy_par *p, int64_t lo, int64_t hi) {
    (((void (*)(mxy_fn *, long long, long long))p->fn->fn))(p->fn, ((long long)lo), ((long long)hi));
}

MXY_FN void mxy_par_for(int64_t lo, int64_t hi, mxy_fn *f, const char *loc) {
    if (hi <= lo) return;
    const char *why = mxy_share_enter("captured by a parallel for");
    mxy_fn_share(f);
    mxy_share_leave(why);
    mxy_par *p = ((mxy_par *)mxy_zalloc(sizeof(mxy_par)));
    (p->lo = lo);
    (p->n = (hi - lo));
    (p->body = mxy_par_for_body);
    (p->fn = f);
    mxy_par_raise(mxy_par_run(p), "a parallel for", loc);
}

MXY_FN void mxy_par_out(mxy_list **lp, const mxy_vw *vw) {
    if (!(*lp)) return;
    mxy_list_unique(lp, vw);
    mxy_list *l = (*lp);
    if (!vw->share) return;
    const char *why = mxy_share_enter("written by a parallel for");
    for (int64_t i = 0; i < l->len; (i++)) vw->share(MXY_AT(l, i));
    mxy_share_leave(why);
}

MXY_FN void mxy_par_map_body(mxy_par *p, int64_t lo, int64_t hi) {
    for (int64_t i = lo; i < hi; (i++)) (p->elem)(p->fn, (p->in + (((size_t)i) * p->isz)), (p->out + (((size_t)i) * p->osz)));
}

MXY_FN mxy_list *mxy_par_map(mxy_list *xs, const mxy_vw *out, mxy_fn *f, void (*elem)(mxy_fn *, const void *, void *), const char *loc) {
    int64_t n = mxy_list_len(xs);
    mxy_list *r = mxy_list_new(out, n);
    if (!n) return r;
    memset(r->data, 0, (((size_t)n) * out->size));
    const char *why = mxy_share_enter("read by par_map");
    mxy_fn_share(f);
    mxy_list_share(xs);
    mxy_share_leave(why);
    mxy_par *p = ((mxy_par *)mxy_zalloc(sizeof(mxy_par)));
    (p->n = n);
    (p->body = mxy_par_map_body);
    (p->fn = f);
    (p->in = xs->data);
    (p->isz = xs->vw->size);
    (p->out = r->data);
    (p->osz = out->size);
    (p->elem = elem);
    (r->len = n);
    char *msg = mxy_par_run(p);
    if (msg) mxy_list_release(r);
    mxy_par_raise(msg, "par_map", loc);
    return r;
}

MXY_FN void mxy_spawn_drop(void *a) {
    mxy_fn_release((*((mxy_fn **)a)));
}

MXY_FN mxy_future *mxy_spawn(const mxy_vw *vw, mxy_fn *f, void (*run)(void *, void *), const char *loc) {
    const char *why = mxy_share_enter("captured by spawn");
    mxy_fn_share(f);
    mxy_share_leave(why);
    mxy_fn **a = ((mxy_fn **)mxy_alloc(sizeof((*a))));
    ((*a) = f);
    mxy_future *t = mxy_future_make(vw, a, run, mxy_spawn_drop);
    (t->catches = 1);
    (t->what = "a spawn block");
    (t->sent = loc);
    mxy_pool_submit(t);
    return t;
}

#endif
