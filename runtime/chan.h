/* moxy runtime: channels and select.

   A channel is a lock, a ring buffer of `cap` values (none when unbuffered)
   and two queues of sleeping threads, senders and receivers. Every operation,
   plain send and recv included, is a select over its cases: lock the channels
   in address order, take the first case that can go now (a value in the
   buffer, room in it, or a thread waiting on the other side, which is handed
   the value directly), and otherwise queue a waiter on each channel and sleep.
   Whoever claims a waiter first (a compare-and-swap on its select's `fired`)
   completes that case for it; the select's other waiters are skipped. Values
   move: a send always consumes its value, delivered or dropped.

   A receive that `need`s a value (a select arm binding v = c.recv()) never
   goes on a closed channel; closing one only wakes its select to look again. */
#ifdef MXY_THREADS
typedef struct mxy_sel {
    int fired;  /* -1 while waiting, the case that went, or -2 once the owner gave up */
    int done;   /* the claimed case's transfer is complete */
    int ok;     /* a value was received or delivered (1), or the channel is closed (0) */
    int recheck; /* a channel a `need` case waits on was closed */
    mxy_parker *parker;
} mxy_sel;

typedef struct mxy_cwait {
    mxy_sel *sel;
    int index;
    int linked;
    int need;
    void *elem;
    struct mxy_cwait *next, *prev;
} mxy_cwait;

typedef struct {
    mxy_cwait *head, *tail;
} mxy_cqueue;

typedef struct mxy_chan {
    int64_t rc;
    mxy_lock lock;
    const mxy_vw *vw;
    int64_t cap, head, len;
    char *buf;
    int closed;
    mxy_cqueue recvq, sendq;
} mxy_chan;

/* one arm of a select: send *elem, or receive into it */
typedef struct mxy_case {
    mxy_chan *ch;
    int send;
    void *elem;
    const mxy_vw *vw;
    int ok;
    int need; /* a receive that goes only with a value, never on close */
} mxy_case;

MXY_FN mxy_chan *mxy_chan_new(const mxy_vw *vw, int64_t cap, const char *loc) {
    if (cap < 0) mxy_panic(loc, "channel capacity %lld is negative", (long long)cap);
#ifdef MXY_GATES
    mxy_gate_adopted(); /* made on the heap, held by the code of a gate (runtime/arena.h) */
#endif
    mxy_chan *c = (mxy_chan *)mxy_zalloc(sizeof(mxy_chan));
    c->rc = 1 | MXY_RC_SHARED; /* made to cross threads: counted with atomics from the start */
    c->vw = vw;
    c->cap = cap;
    if (cap) c->buf = (char *)mxy_alloc((size_t)cap * vw->size);
    mxy_lock_init(&c->lock);
    return c;
}

MXY_INLINE mxy_chan *mxy_chan_retain(mxy_chan *c) {
    if (c) mxy_rc_inc(&c->rc);
    return c;
}

MXY_FN void mxy_chan_release(mxy_chan *c) {
    if (!c || !mxy_rc_dec(&c->rc)) return;
    for (int64_t i = 0; i < c->len; i++) mxy_vw_drop(c->vw, c->buf + ((c->head + i) % c->cap) * c->vw->size);
    free(c->buf);
    mxy_lock_free(&c->lock);
    free(c);
}

MXY_FN void mxy_cq_push(mxy_cqueue *q, mxy_cwait *w) {
    w->prev = q->tail;
    w->next = NULL;
    if (q->tail) q->tail->next = w;
    else q->head = w;
    q->tail = w;
    w->linked = 1;
}

MXY_FN void mxy_cq_unlink(mxy_cqueue *q, mxy_cwait *w) {
    if (w->prev) w->prev->next = w->next;
    else q->head = w->next;
    if (w->next) w->next->prev = w->prev;
    else q->tail = w->prev;
    w->linked = 0;
}

/* the first waiter whose select is still open, claimed for its case */
MXY_FN mxy_cwait *mxy_cq_take(mxy_cqueue *q) {
    while (q->head) {
        mxy_cwait *w = q->head;
        mxy_cq_unlink(q, w);
        int open = -1;
        if (__atomic_compare_exchange_n(&w->sel->fired, &open, w->index, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            return w;
    }
    return NULL;
}

MXY_FN void mxy_sel_finish(mxy_sel *s, int ok) {
    mxy_parker *p = s->parker;
    mxy_lock_take(&p->lock);
    s->ok = ok;
    __atomic_store_n(&s->done, 1, __ATOMIC_RELEASE);
    mxy_park_wake(p);
    mxy_lock_give(&p->lock);
}

/* with a channel locked: a closed channel woke a waiter that needs a value */
MXY_FN void mxy_sel_recheck(mxy_sel *s) {
    mxy_parker *p = s->parker;
    mxy_lock_take(&p->lock);
    s->recheck = 1;
    mxy_park_wake(p);
    mxy_lock_give(&p->lock);
}

MXY_INLINE char *mxy_chan_slot(mxy_chan *c, int64_t i) { return c->buf + ((c->head + i) % c->cap) * c->vw->size; }

/* with the channel locked: complete the case now if it can go */
MXY_FN int mxy_case_try(mxy_case *k) {
    mxy_chan *c = k->ch;
    size_t size = c->vw->size;
    mxy_cwait *w;
    if (k->send) {
        if (c->closed) {
            k->ok = 0;
            return 1;
        }
        if ((w = mxy_cq_take(&c->recvq))) {
            memcpy(w->elem, k->elem, size);
            mxy_sel_finish(w->sel, 1);
        } else if (c->len < c->cap) {
            memcpy(mxy_chan_slot(c, c->len), k->elem, size);
            c->len++;
        } else {
            return 0;
        }
        k->ok = 1;
        return 1;
    }
    if (c->len) {
        memcpy(k->elem, mxy_chan_slot(c, 0), size);
        c->head = (c->head + 1) % c->cap;
        c->len--;
        /* room again: a waiting sender's value takes it */
        if ((w = mxy_cq_take(&c->sendq))) {
            memcpy(mxy_chan_slot(c, c->len), w->elem, size);
            c->len++;
            mxy_sel_finish(w->sel, 1);
        }
        k->ok = 1;
        return 1;
    }
    if ((w = mxy_cq_take(&c->sendq))) {
        memcpy(k->elem, w->elem, size);
        mxy_sel_finish(w->sel, 1);
        k->ok = 1;
        return 1;
    }
    if (c->closed && !k->need) {
        k->ok = 0;
        return 1;
    }
    return 0;
}

/* with the channel locked: the case can still go some day */
MXY_INLINE int mxy_case_live(mxy_case *k) { return k->ch && !(k->need && k->ch->closed && !k->ch->len); }

/* the distinct channels of the cases, in address order */
MXY_FN int mxy_sel_order(mxy_case *cs, int n, mxy_chan **out) {
    int m = 0;
    for (int i = 0; i < n; i++) {
        mxy_chan *c = cs[i].ch;
        if (!c) continue;
        int j = 0;
        while (j < m && (uintptr_t)out[j] < (uintptr_t)c) j++;
        if (j < m && out[j] == c) continue;
        memmove(out + j + 1, out + j, (size_t)(m - j) * sizeof(mxy_chan *));
        out[j] = c;
        m++;
    }
    return m;
}

static MXY_TLS unsigned mxy_sel_turn;

/* waits for one case. Returns the case that went (its `ok` says whether a
   value moved or the channel was closed), n for default or a timeout, or -1
   when the running task was cancelled. A case with a null channel never goes,
   nor does a `need` case on a closed channel; a select left with no case that
   can go, and no default or timeout, panics instead of sleeping forever.
   timeout_ms < 0 waits without limit. */
MXY_FN int mxy_select(mxy_case *cs, int n, int has_default, int64_t timeout_ms, const char *loc) {
    mxy_chan *few[8] = {0};
    mxy_cwait fw[8];
    mxy_chan **chans = n <= 8 ? few : (mxy_chan **)mxy_alloc((size_t)n * sizeof(mxy_chan *));
    mxy_cwait *ws = n <= 8 ? fw : (mxy_cwait *)mxy_alloc((size_t)n * sizeof(mxy_cwait));
    int m = mxy_sel_order(cs, n, chans);
    for (int i = 0; i < n; i++)
        if (cs[i].send && cs[i].ch) mxy_vw_share_as(cs[i].vw, cs[i].elem, "sent on a channel");
#ifdef MXY_GATES
    /* a received value was made by another thread, on the heap (runtime/arena.h) */
    for (int i = 0; i < n; i++)
        if (!cs[i].send && cs[i].ch) mxy_gate_adopted();
#endif
    if (mxy_ndirty) mxy_globals_share();
    if (!m && !has_default && timeout_ms < 0) mxy_panic(loc, "select has no channel to wait on");
    double deadline = timeout_ms > 0 ? mxy_now_ms() + (double)timeout_ms : 0;
    int result = -1;
    for (;;) {
        int decided = mxy_cancelled(), live = 0;
        if (!decided) {
            for (int i = 0; i < m; i++) mxy_lock_take(&chans[i]->lock);
            unsigned start = n > 1 ? mxy_sel_turn++ : 0;
            for (int k = 0; k < n && result < 0; k++) {
                int i = (int)((start + (unsigned)k) % (unsigned)n);
                if (cs[i].ch && mxy_case_try(&cs[i])) result = i;
            }
            if (result < 0 && (has_default || timeout_ms == 0)) result = n;
            for (int i = 0; i < n; i++) live += mxy_case_live(&cs[i]);
            decided = result >= 0;
            if (decided || (!live && timeout_ms < 0))
                for (int i = m - 1; i >= 0; i--) mxy_lock_give(&chans[i]->lock);
            if (!decided && !live && timeout_ms < 0)
                mxy_panic(loc, "select waits only on closed channels, in arms that need a value");
        }
        if (decided) break;
        mxy_sel sel = {-1, 0, 0, 0, mxy_parker_self()};
        for (int i = 0; i < n; i++) {
            ws[i].linked = 0;
            if (!cs[i].ch) continue;
            ws[i].sel = &sel;
            ws[i].index = i;
            ws[i].need = cs[i].need;
            ws[i].elem = cs[i].elem;
            mxy_cq_push(cs[i].send ? &cs[i].ch->sendq : &cs[i].ch->recvq, &ws[i]);
        }
        for (int i = m - 1; i >= 0; i--) mxy_lock_give(&chans[i]->lock);
        mxy_parker *p = sel.parker;
        int late = 0;
        mxy_block_begin();
        mxy_lock_take(&p->lock);
        while (!__atomic_load_n(&sel.done, __ATOMIC_ACQUIRE) && !sel.recheck && !mxy_cancelled()) {
            if (timeout_ms < 0) {
                mxy_park(p);
                continue;
            }
            double left = deadline - mxy_now_ms();
            if (left <= 0) {
                late = 1;
                break;
            }
            mxy_park_ms(p, (int64_t)left + 1);
        }
        mxy_lock_give(&p->lock);
        mxy_block_end();
        int open = -1;
        if (!__atomic_load_n(&sel.done, __ATOMIC_ACQUIRE) &&
            !__atomic_compare_exchange_n(&sel.fired, &open, -2, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            /* claimed while giving up: the other side is finishing the transfer */
            mxy_lock_take(&p->lock);
            while (!__atomic_load_n(&sel.done, __ATOMIC_ACQUIRE)) mxy_park(p);
            mxy_lock_give(&p->lock);
        }
        for (int i = 0; i < m; i++) mxy_lock_take(&chans[i]->lock);
        for (int i = 0; i < n; i++)
            if (ws[i].linked) mxy_cq_unlink(cs[i].send ? &cs[i].ch->sendq : &cs[i].ch->recvq, &ws[i]);
        for (int i = m - 1; i >= 0; i--) mxy_lock_give(&chans[i]->lock);
        int fired = __atomic_load_n(&sel.fired, __ATOMIC_ACQUIRE);
        if (fired >= 0) {
            cs[fired].ok = sel.ok;
            result = fired;
        } else if (mxy_cancelled()) {
            result = -1;
        } else if (late || !sel.recheck) {
            result = n;
        } else {
            continue; /* a closed channel took a case away: look at the rest again */
        }
        break;
    }
    for (int i = 0; i < n; i++)
        if (cs[i].send && !(i == result && cs[i].ok)) mxy_vw_drop(cs[i].vw, cs[i].elem);
    if (chans != few) free(chans);
    if (ws != fw) free(ws);
    return result;
}

/* 1 when the value was delivered, 0 when the channel is closed, -1 when the
   running task was cancelled; the value is consumed either way */
MXY_FN int mxy_chan_send(mxy_chan *c, void *elem, const char *loc) {
    if (!c) mxy_panic(loc, "send on a null channel");
    mxy_case k = {c, 1, elem, c->vw, 0, 0};
    return mxy_select(&k, 1, 0, -1, loc) == 0 ? k.ok : -1;
}

/* c.send(v): whether the value was delivered */
MXY_FN bool mxy_chan_put(mxy_chan *c, void *elem, const char *loc) { return mxy_chan_send(c, elem, loc) > 0; }

/* 1 with a value in *elem, 0 when the channel is closed and empty, -1 when
   the running task was cancelled */
MXY_FN int mxy_chan_recv(mxy_chan *c, void *elem, const char *loc) {
    if (!c) mxy_panic(loc, "receive from a null channel");
    mxy_case k = {c, 0, elem, c->vw, 0, 0};
    return mxy_select(&k, 1, 0, -1, loc) == 0 ? k.ok : -1;
}

/* wakes every waiter; values already buffered can still be received */
MXY_FN void mxy_chan_close(mxy_chan *c, const char *loc) {
    if (!c) mxy_panic(loc, "close of a null channel");
    if (mxy_ndirty) mxy_globals_share();
    mxy_lock_take(&c->lock);
    if (!c->closed) {
        c->closed = 1;
        mxy_cwait *w;
        while ((w = c->recvq.head)) {
            mxy_cq_unlink(&c->recvq, w);
            int open = -1;
            if (w->need) mxy_sel_recheck(w->sel);
            else if (__atomic_compare_exchange_n(&w->sel->fired, &open, w->index, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
                mxy_sel_finish(w->sel, 0);
        }
        while ((w = mxy_cq_take(&c->sendq))) mxy_sel_finish(w->sel, 0);
    }
    mxy_lock_give(&c->lock);
}

MXY_FN void mxy_copy_chan(void *dst, const void *src) { *(mxy_chan **)dst = mxy_chan_retain(*(mxy_chan *const *)src); }
MXY_FN void mxy_drop_chan(void *p) { mxy_chan_release(*(mxy_chan **)p); }
static const mxy_vw mxy_vw_chan __attribute__((unused)) = {sizeof(mxy_chan *), mxy_copy_chan, mxy_drop_chan, mxy_eq_ptr, mxy_hash_ptr, NULL, NULL, "chan", NULL};
#else
typedef struct mxy_chan mxy_chan;
#endif
