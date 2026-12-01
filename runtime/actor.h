/* moxy runtime: actors.

   An actor is a ref object whose fields only its own methods touch, one
   message at a time. Its mailbox follows the object header. A message is a
   Future (pool.h) holding the method's arguments: senders push it on the
   mailbox's stack with one compare-and-swap and count it in `pending`; the
   sender that takes `pending` from 0 to 1 schedules the mailbox on the pool,
   as a deque entry with its low bit set. The worker that runs the entry takes
   the whole stack at once, reverses it into arrival order, and handles
   messages until none are pending, or until MXY_ACTOR_BATCH of them, when it
   queues the mailbox behind other work so a busy actor can't starve the rest.
   An idle actor costs its object and nothing else: no thread, no task.

   A message that waits (an await, a channel, a socket) parks with its worker
   context, and its actor stays busy until it resumes and finishes: messages
   never interleave. A message is never cancelled: dropping its Future only
   gives up its result.

   Each message runs inside a panic boundary (catch.h). A panic fails the
   message, whose awaiter gets the panic, and the actor goes on with the next
   one; a cast's panic is printed, since nobody awaits it.

   The scheduled mailbox holds a reference to its actor, given back once
   nothing is pending, so an actor lives while it is referenced or has
   messages to handle, and its Drop runs after the last one. A message's
   Future holds its actor weakly (the memory, not the fields), so a handle
   kept or leaked past the actor's end doesn't keep the actor's state. */
#ifdef MXY_THREADS
typedef struct mxy_mbox {
    mxy_future *stack;      /* sent and not yet taken: newest first */
    mxy_future *queue;      /* taken, oldest first: only the running drain touches it */
    int64_t pending;        /* sent and not yet handled; 0: idle and not scheduled */
    struct mxy_mbox *waits; /* the actor this one's running message awaits (mxy_actors.lock) */
    const char *wloc;       /* where it awaits it */
} mxy_mbox;

#define MXY_ACTOR_BATCH 64

MXY_INLINE mxy_mbox *mxy_actor_mbox(void *a) { return (mxy_mbox *)((char *)a + sizeof(mxy_obj)); }
MXY_INLINE void *mxy_mbox_actor(mxy_mbox *mb) { return (char *)mb - sizeof(mxy_obj); }
MXY_INLINE const char *mxy_mbox_name(mxy_mbox *mb) { return ((mxy_obj *)mxy_mbox_actor(mb))->type->name; }

/* a new actor: counted with atomics from the start, since any thread may send
   to it, and never marked further (its fields stay with its messages) */
MXY_FN void *mxy_actor_new(const mxy_type *t, mxy_site *site) {
    mxy_obj *o = (mxy_obj *)mxy_obj_new(t, site);
    o->count |= MXY_OBJ_SHARED;
    return o;
}

/* runs one message on this thread, inside a boundary, and settles its Future */
MXY_FN void mxy_actor_handle(mxy_future *f) {
    mxy_future *outer = mxy_cur_task;
    f->outer = NULL;
    mxy_cur_task = f;
    __atomic_store_n(&f->runner, mxy_parker_self(), __ATOMIC_SEQ_CST);
#ifdef MXY_GATES
    /* a message allocates on the heap: its actor outlives any gate */
    mxy_gate_state gates = mxy_gate_leave();
#endif
    char *failed = mxy_caught_run(f->run, f->args, f->result);
#ifdef MXY_GATES
    mxy_gate_resume(gates);
#endif
    if (f->vw->size && !failed) mxy_vw_share_as(f->vw, f->result, "returned from an actor message");
    if (mxy_ndirty) mxy_globals_share();
    mxy_task_drop_args(f);
    mxy_cur_task = outer;
    if (__atomic_load_n(&f->refs, __ATOMIC_ACQUIRE) == 1) {
        /* a cast, or a call whose handles are all gone: nobody can be waiting */
        f->failed = failed;
        __atomic_store_n(&f->state, MXY_TASK_DONE, __ATOMIC_RELEASE);
        if (failed) mxy_task_report(f);
    } else {
        mxy_task_finish(f, failed);
    }
    mxy_task_unref(f);
}

MXY_FN void mxy_actor_drain(mxy_mbox *mb) {
    for (int n = 0;; n++) {
        if (n == MXY_ACTOR_BATCH) {
            mxy_pool_submit_last((mxy_future *)((uintptr_t)mb | 1));
            return;
        }
        mxy_future *f = mb->queue;
        if (!f) {
            /* every pending message was pushed before it was counted */
            mxy_future *s = __atomic_exchange_n(&mb->stack, NULL, __ATOMIC_ACQUIRE);
            while (s) {
                mxy_future *next = s->mnext;
                s->mnext = f;
                f = s;
                s = next;
            }
        }
        mb->queue = f->mnext;
        mxy_actor_handle(f);
        if (__atomic_sub_fetch(&mb->pending, 1, __ATOMIC_ACQ_REL) == 0) {
            mxy_obj_release(mxy_mbox_actor(mb));
            return;
        }
    }
}

/* a message to `actor`, in one block with room for its arguments (`size`
   bytes at f->args), which the sender fills before mxy_actor_post.
   run(args, result) calls the method. A call (call = 1) has a handle, its
   Future; a cast has none: its message only lives in the mailbox */
MXY_FN mxy_future *mxy_actor_message(void *actor, const mxy_vw *vw, size_t size, void (*run)(void *, void *),
                                     void (*drop_args)(void *), int call, const char *what, const char *sent) {
    mxy_pool_start();
#ifdef MXY_GATES
    if (call) mxy_gate_adopted(); /* the handle is on the heap, held by the code of a gate (runtime/arena.h) */
#endif
    size_t head = (sizeof(mxy_future) + 15) & ~(size_t)15;
    size_t res = ((vw->size ? vw->size : 1) + 15) & ~(size_t)15;
    mxy_future *f = (mxy_future *)mxy_zalloc(head + res + size);
    f->refs = call ? 2 : 1;
    f->handles = call ? 1 : 0;
    f->state = MXY_TASK_RUNNING; /* the mailbox's: an await never runs it in place */
    f->vw = vw;
    f->result = (char *)f + head;
    f->args = (char *)f + head + res;
    f->packed = 1;
    f->run = run;
    f->drop_args = drop_args;
    f->what = what;
    f->sent = sent;
    f->mbox = mxy_actor_mbox(actor);
    mxy_obj_weak_retain(actor);
    return f;
}

/* posts a message made by mxy_actor_message: its Future for a call, NULL for a cast */
MXY_FN mxy_future *mxy_actor_post(void *actor, mxy_future *f) {
    int call = f->handles != 0;
    mxy_mbox *mb = f->mbox;
    if (mxy_ndirty) mxy_globals_share();
    mxy_future *top = __atomic_load_n(&mb->stack, __ATOMIC_RELAXED);
    do f->mnext = top;
    while (!__atomic_compare_exchange_n(&mb->stack, &top, f, 1, __ATOMIC_RELEASE, __ATOMIC_RELAXED));
    if (__atomic_fetch_add(&mb->pending, 1, __ATOMIC_ACQ_REL) == 0) {
        mxy_obj_retain(actor);
        mxy_pool_submit((mxy_future *)((uintptr_t)mb | 1));
    }
    return call ? f : NULL;
}

MXY_FN MXY_NORETURN void mxy_actor_null(const char *loc) { mxy_panic(loc, "message to a null actor"); }

/* Deadlocks: a message of actor A awaiting a message of B, while B's running
   message awaits A's, can never finish. Each actor notes which actor its
   running message awaits (holding a reference, so the note stays valid), and
   an await that would close a cycle panics instead, naming every await in it */
static struct {
    int state;
    mxy_lock lock;
} mxy_actors;

MXY_FN mxy_lock *mxy_actors_lock(void) {
    if (__atomic_load_n(&mxy_actors.state, __ATOMIC_ACQUIRE) != 2) {
        int s = 0;
        if (__atomic_compare_exchange_n(&mxy_actors.state, &s, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            mxy_lock_init(&mxy_actors.lock);
            __atomic_store_n(&mxy_actors.state, 2, __ATOMIC_RELEASE);
        } else {
            while (__atomic_load_n(&mxy_actors.state, __ATOMIC_ACQUIRE) != 2) mxy_yield();
        }
    }
    return &mxy_actors.lock;
}

MXY_FN void mxy_actor_wait_begin(mxy_future *f, const char *loc) {
    mxy_mbox *me = mxy_cur_task->mbox, *to = f->mbox;
    if (to == me)
        mxy_panic(loc, "deadlock: actor %s awaits a message to itself, which can't start until this one ends; "
                       "call the method on self instead",
                  mxy_mbox_name(me));
    /* the message holds its actor weakly: gone means every message of it is done */
    if (!mxy_obj_weak_load(mxy_mbox_actor(to))) return;
    mxy_lock *l = mxy_actors_lock();
    mxy_lock_take(l);
    for (mxy_mbox *x = to; x; x = x->waits) {
        if (x != me) continue;
        mxy_buf b = {0};
        mxy_buf_printf(&b, "deadlock: actor %s awaits actor %s at %s", mxy_mbox_name(me), mxy_mbox_name(to), loc ? loc : "?");
        for (mxy_mbox *y = to; y != me; y = y->waits)
            mxy_buf_printf(&b, ", and actor %s awaits actor %s at %s", mxy_mbox_name(y), mxy_mbox_name(y->waits),
                           y->wloc ? y->wloc : "?");
        mxy_lock_give(l);
        mxy_obj_release(mxy_mbox_actor(to));
        mxy_buf_putc(&b, '\0');
        mxy_panic(NULL, "%s", b.data);
    }
    me->waits = to; /* holding the reference weak_load gave */
    me->wloc = loc;
    mxy_lock_give(l);
}

MXY_FN void mxy_actor_wait_end(void) {
    mxy_mbox *me = mxy_cur_task->mbox;
    mxy_lock *l = mxy_actors_lock();
    mxy_lock_take(l);
    mxy_mbox *to = me->waits;
    me->waits = NULL;
    mxy_lock_give(l);
    if (to) mxy_obj_release(mxy_mbox_actor(to));
}
#endif
