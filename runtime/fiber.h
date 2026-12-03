/* moxy runtime: fibers, so a task that waits doesn't hold its worker thread.

   Each pool worker runs its loop on a context, at first the thread's own
   stack. A task runs on whichever context picked it up, with no switch. When
   it waits (an await, a channel, a socket in std/net) its context parks: the
   worker switches to a spare context, which carries on with the loop, and the
   parked one keeps the task's stack. Waking it puts it on its worker's ready
   list; the worker resumes ready contexts before it takes new tasks, and the
   context it leaves becomes a spare. A context only ever runs on the worker
   that made it, so thread-locals mean the same thing after a switch. The
   ones that describe the running code (the task, the location, the drop and
   share worklists, the crossing being marked) are saved and restored with
   the context. The globals noted as written (core.h) are the thread's: any
   crossing on the worker marks them, which is only ever earlier than the
   writer's own next crossing.

   A context holding a lock (lock (x) { ... }, std/sync) doesn't switch when
   it waits: another context on the same worker that wants the lock would
   block the thread the holder needs in order to resume. It sleeps its
   thread instead, as without fibers, and the pool starts a stand-in.

   The switch is a few instructions of assembly on x86_64 and arm64 (macOS,
   Linux, the BSDs) and a Win32 fiber on Windows. Without MXY_FIBERS (other
   targets, tcc) a waiting task sleeps its thread, and the pool starts a
   stand-in, as before.

   A context that finishes its task becomes a spare. A thread keeps at most
   MXY_FIBER_KEEP spares with stacks; past that, the stacks of the others go
   back to the system, so a burst of waiting tasks doesn't hold its memory
   once it's over. The context itself stays, without a stack, for the next
   one: its parker may still be woken by whoever last knew it (a cancel, a
   socket), and parkers live as long as the program (thread.h).

   A thread outside the pool gets the same machinery the first time it calls
   an async function (loop.h): its own stack becomes its first context, and
   its spare contexts run that thread's loop instead of the pool's. */
#ifdef MXY_THREADS
typedef struct mxy_future mxy_future;
static MXY_TLS mxy_future *mxy_cur_task;

typedef struct mxy_fibers mxy_fibers;
MXY_FN void mxy_pool_nudge(mxy_fibers *fb);

#ifdef MXY_FIBERS
#ifndef _WIN32
#include <sys/mman.h>
#endif

/* AddressSanitizer has to be told about every stack switch */
#if defined(__SANITIZE_ADDRESS__)
#define MXY_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define MXY_ASAN 1
#endif
#endif
#ifdef MXY_ASAN
void __sanitizer_start_switch_fiber(void **fake_stack_save, const void *bottom, size_t size);
void __sanitizer_finish_switch_fiber(void *fake_stack_save, const void **bottom_old, size_t *size_old);
#endif

/* so is ThreadSanitizer: each context is a fiber of its own to it */
#if defined(__SANITIZE_THREAD__)
#define MXY_TSAN 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define MXY_TSAN 1
#endif
#endif
#ifdef MXY_TSAN
void *__tsan_get_current_fiber(void);
void *__tsan_create_fiber(unsigned flags);
void __tsan_switch_to_fiber(void *fiber, unsigned flags);
void __tsan_destroy_fiber(void *fiber);
#endif

/* reserved address space; pages are only committed as the stack grows */
#define MXY_FIBER_STACK ((size_t)8 << 20)

/* spare contexts a thread keeps with their stacks */
#ifndef MXY_FIBER_KEEP
#define MXY_FIBER_KEEP 16
#endif

/* stacks mapped now, across threads */
static int64_t mxy_fiber_mapped;

typedef struct mxy_fibers mxy_fibers;

typedef struct mxy_ctx {
    void *sp;          /* the saved stack pointer, or the Win32 fiber */
    mxy_parker parker;
    mxy_fibers *home;
    mxy_future *task;  /* the thread-locals of the code running on this context */
    const char *here;
    mxy_drops drops;
    mxy_drops sharing;
    const char *why;
    void *catching;    /* the panic boundary of the code running here (catch.h) */
#ifdef MXY_GATES
    mxy_gate_state gates; /* the gates open in the task parked here (runtime/arena.h) */
#endif
    struct mxy_ctx *next;
    char *map;         /* the stack's mapping (the Win32 fiber is sp), or NULL: a thread's own stack, or none */
    size_t mapsize;
#ifdef MXY_TSAN
    void *tsan;
#endif
#ifdef MXY_ASAN
    void *fake;
    const void *bottom;
    size_t extent;
#endif
} mxy_ctx;

struct mxy_fibers {
    mxy_ctx *cur;           /* running now */
    mxy_ctx *spares;        /* idle in the worker loop: resuming one continues the loop */
    int nspares;
    mxy_ctx *bare;          /* contexts whose stacks were given back, to reuse */
    mxy_ctx *from;          /* the context the last switch left */
    int held;               /* contexts parked in the middle of a task */
    int napping;            /* the worker sleeps waiting for work */
    mxy_lock rlock;
    mxy_ctx *rhead, *rtail; /* woken contexts waiting to run here */
    void (*loop)(void *);
    void *arg;
    mxy_future *start;      /* an async call whose body the next spare to run begins (loop.h) */
    int watched;            /* a host run loop wants to hear of every wakeup (loop.h) */
    void (*wake)(mxy_fibers *); /* rouses the thread when work arrives; NULL for a pool worker */
};

MXY_FN void mxy_ctx_entry(mxy_ctx *c);

#ifdef _WIN32
static void __stdcall mxy_ctx_entry_win(void *arg) { mxy_ctx_entry((mxy_ctx *)arg); }
#elif defined(__x86_64__)
/* saves the callee-saved registers, mxcsr and the x87 control word on this
   stack, stores the stack pointer in *save, and restores the same from `to`.
   The parameters are read as rdi and rsi, so gcc's -Wextra calls them unused,
   and a naked function can't name them (clang refuses) */
static __attribute__((naked, noinline, unused)) void mxy_ctx_jump(void **save __attribute__((unused)),
                                                                  void *to __attribute__((unused))) {
    __asm__ volatile("pushq %rbp\n\t"
                     "pushq %rbx\n\t"
                     "pushq %r12\n\t"
                     "pushq %r13\n\t"
                     "pushq %r14\n\t"
                     "pushq %r15\n\t"
                     "subq $8, %rsp\n\t"
                     "stmxcsr (%rsp)\n\t"
                     "fnstcw 4(%rsp)\n\t"
                     "movq %rsp, (%rdi)\n\t"
                     "movq %rsi, %rsp\n\t"
                     "ldmxcsr (%rsp)\n\t"
                     "fldcw 4(%rsp)\n\t"
                     "addq $8, %rsp\n\t"
                     "popq %r15\n\t"
                     "popq %r14\n\t"
                     "popq %r13\n\t"
                     "popq %r12\n\t"
                     "popq %rbx\n\t"
                     "popq %rbp\n\t"
                     "ret\n\t");
}

/* a new context's first return lands here: entry(ctx), from r13 and r12 */
static __attribute__((naked, noinline, unused)) void mxy_ctx_start(void) {
    __asm__ volatile("movq %r12, %rdi\n\t"
                     "callq *%r13\n\t"
                     "ud2\n\t");
}

MXY_FN void *mxy_ctx_frame(char *top, mxy_ctx *c) {
    uint64_t *sp = (uint64_t *)(void *)top;
    *--sp = (uint64_t)(uintptr_t)mxy_ctx_start;
    *--sp = 0;                             /* rbp */
    *--sp = 0;                             /* rbx */
    *--sp = (uint64_t)(uintptr_t)c;        /* r12 */
    *--sp = (uint64_t)(uintptr_t)mxy_ctx_entry; /* r13 */
    *--sp = 0;                             /* r14 */
    *--sp = 0;                             /* r15 */
    *--sp = 0x0000037f00001f80ull;         /* default x87 control word and mxcsr */
    return sp;
}
#else
/* gcc before 15 ignores `naked` on arm64, so this is an ordinary function
   and the compiler saves what the switch clobbers: every register but sp
   and fp, which go on this stack with the resume address. The stack pointer
   is stored in *save; `to` is a stack holding fp, pc, x0 and lr */
#ifdef __APPLE__
#define MXY_X18
#else
#define MXY_X18 "x18",
#endif
static __attribute__((noinline, unused)) void mxy_ctx_jump(void **save, void *to) {
    register void **x0 __asm__("x0") = save;
    register void *x1 __asm__("x1") = to;
    __asm__ volatile("sub sp, sp, #32\n\t"
                     "adr x9, 1f\n\t"
                     "stp x29, x9, [sp]\n\t"
                     "stp xzr, xzr, [sp, #16]\n\t"
                     "mov x9, sp\n\t"
                     "str x9, [x0]\n\t"
                     "mov sp, x1\n\t"
                     "ldp x29, x9, [sp]\n\t"
                     "ldp x0, x30, [sp, #16]\n\t"
                     "add sp, sp, #32\n\t"
                     "ret x9\n"
                     "1:\n\t"
                     : "+r"(x0), "+r"(x1)
                     :
                     : "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15",
                       "x16", "x17", MXY_X18 "x19", "x20", "x21", "x22", "x23", "x24", "x25", "x26", "x27", "x28",
                       "x30", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "v12", "v13",
                       "v14", "v15", "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23", "v24", "v25", "v26",
                       "v27", "v28", "v29", "v30", "v31", "cc", "memory");
}
#undef MXY_X18

/* a new context starts in entry(ctx), on a fresh frame, returning nowhere */
MXY_FN void *mxy_ctx_frame(char *top, mxy_ctx *c) {
    uint64_t *sp = (uint64_t *)(void *)(top - 32);
    sp[0] = 0;                                  /* fp */
    sp[1] = (uint64_t)(uintptr_t)mxy_ctx_entry; /* pc */
    sp[2] = (uint64_t)(uintptr_t)c;             /* x0 */
    sp[3] = 0;                                  /* lr */
    return sp;
}
#endif

MXY_FN mxy_ctx *mxy_ctx_alloc(mxy_fibers *fb) {
    mxy_ctx *c = (mxy_ctx *)mxy_zalloc(sizeof(mxy_ctx));
    c->home = fb;
    mxy_lock_init(&c->parker.lock);
    mxy_cond_init(&c->parker.cond);
    c->parker.ctx = c;
#ifdef MXY_TSAN
    c->tsan = __tsan_create_fiber(0);
#endif
    return c;
}

/* a context that starts by running the worker loop: a bare one given a new stack, or a new one */
MXY_FN mxy_ctx *mxy_ctx_new(mxy_fibers *fb) {
    mxy_ctx *c = fb->bare;
    if (c) {
        fb->bare = c->next;
        c->next = NULL;
#ifdef MXY_TSAN
        c->tsan = __tsan_create_fiber(0);
#endif
    } else {
        c = mxy_ctx_alloc(fb);
    }
#ifdef _WIN32
    c->sp = CreateFiberEx((size_t)64 << 10, MXY_FIBER_STACK, 1 /* FIBER_FLAG_FLOAT_SWITCH */, mxy_ctx_entry_win, c);
    if (!c->sp) mxy_panic(NULL, "cannot create a fiber for a task");
    c->map = (char *)c->sp;
#else
    size_t page = (size_t)sysconf(_SC_PAGESIZE);
    size_t size = MXY_FIBER_STACK + page;
    char *m = (char *)mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (m == (char *)MAP_FAILED) mxy_panic(NULL, "out of memory for a task stack");
    mprotect(m, page, PROT_NONE); /* a guard page: overflowing faults instead of corrupting */
    char *top = (char *)((uintptr_t)(m + size) & ~(uintptr_t)15);
    c->sp = mxy_ctx_frame(top, c);
    c->map = m;
    c->mapsize = size;
#ifdef MXY_ASAN
    c->bottom = m + page;
    c->extent = (size_t)(top - (m + page));
#endif
#endif
    __atomic_fetch_add(&mxy_fiber_mapped, 1, __ATOMIC_RELAXED);
    return c;
}

/* gives a spare's stack back; the context is kept bare. Never the running one */
MXY_FN void mxy_ctx_unmap(mxy_fibers *fb, mxy_ctx *c) {
#ifdef _WIN32
    DeleteFiber(c->map);
#else
    munmap(c->map, c->mapsize);
#endif
#ifdef MXY_TSAN
    __tsan_destroy_fiber(c->tsan);
    c->tsan = NULL;
#endif
    c->map = NULL;
    c->sp = NULL;
    c->next = fb->bare;
    fb->bare = c;
    __atomic_fetch_sub(&mxy_fiber_mapped, 1, __ATOMIC_RELAXED);
}

/* past MXY_FIBER_KEEP spares, the others (not `keep`, the one running) lose their stacks */
MXY_FN void mxy_fibers_trim(mxy_fibers *fb, mxy_ctx *keep) {
    mxy_ctx **at = &fb->spares;
    while (fb->nspares > MXY_FIBER_KEEP && *at) {
        mxy_ctx *c = *at;
        if (c == keep || !c->map) {
            at = &c->next;
            continue;
        }
        *at = c->next;
        fb->nspares--;
        mxy_ctx_unmap(fb, c);
    }
}

/* a spare context to switch to, made if there is none */
MXY_FN mxy_ctx *mxy_ctx_spare(mxy_fibers *fb) {
    mxy_ctx *s = fb->spares;
    if (!s) return mxy_ctx_new(fb);
    fb->spares = s->next;
    fb->nspares--;
    return s;
}

/* task stacks mapped now, for tests and soak runs */
MXY_FN int64_t mxy_fiber_stacks(void) { return __atomic_load_n(&mxy_fiber_mapped, __ATOMIC_RELAXED); }

/* the worker thread's own stack becomes its first context */
MXY_FN void mxy_fibers_init(mxy_fibers *fb, void (*loop)(void *), void *arg) {
    mxy_ctx *c = mxy_ctx_alloc(fb);
#ifdef MXY_TSAN
    c->tsan = __tsan_get_current_fiber();
#endif
#ifdef _WIN32
    c->sp = ConvertThreadToFiberEx(NULL, 1 /* FIBER_FLAG_FLOAT_SWITCH */);
    if (!c->sp) c->parker.ctx = NULL; /* no fiber: this worker parks its thread */
#endif
    mxy_lock_init(&fb->rlock);
    fb->cur = c;
    fb->loop = loop;
    fb->arg = arg;
    mxy_my_parker = &c->parker;
}

MXY_INLINE void mxy_fiber_arrived(mxy_fibers *fb, void *fake) {
#ifdef MXY_ASAN
    __sanitizer_finish_switch_fiber(fake, &fb->from->bottom, &fb->from->extent);
#else
    (void)fb;
    (void)fake;
#endif
}

/* runs `to` on this thread; returns when something switches back here */
MXY_FN void mxy_fiber_switch(mxy_fibers *fb, mxy_ctx *to) {
    mxy_ctx *me = fb->cur;
    me->task = mxy_cur_task;
    me->here = mxy_here;
    me->drops = mxy_dropping;
    me->sharing = mxy_sharing;
    me->why = mxy_share_why;
    me->catching = mxy_catching;
#ifdef MXY_GATES
    me->gates = mxy_gate_leave();
    mxy_gate_resume(to->gates);
#endif
    fb->cur = to;
    fb->from = me;
    mxy_cur_task = to->task;
    mxy_here = to->here;
    mxy_dropping = to->drops;
    mxy_sharing = to->sharing;
    mxy_share_why = to->why;
    mxy_catching = to->catching;
    mxy_my_parker = &to->parker;
#ifdef MXY_ASAN
    __sanitizer_start_switch_fiber(&me->fake, to->bottom, to->extent);
#endif
#ifdef MXY_TSAN
    __tsan_switch_to_fiber(to->tsan, 0);
#endif
#ifdef _WIN32
    SwitchToFiber(to->sp);
#else
    mxy_ctx_jump(&me->sp, to->sp);
#endif
#ifdef MXY_ASAN
    mxy_fiber_arrived(fb, me->fake);
#endif
}

MXY_FN void mxy_ctx_entry(mxy_ctx *c) {
    mxy_fiber_arrived(c->home, NULL);
    c->home->loop(c->home->arg);
    abort();
}

/* the running context parks: the worker carries on in a spare context */
MXY_FN void mxy_fiber_suspend(mxy_fibers *fb) {
    mxy_ctx *s = mxy_ctx_spare(fb);
    fb->held++;
    mxy_fiber_switch(fb, s);
}

/* the worker loop: resume a woken context, if there is one, leaving this one as a spare */
MXY_FN int mxy_fiber_resume(mxy_fibers *fb) {
    if (!__atomic_load_n(&fb->rhead, __ATOMIC_SEQ_CST)) return 0;
    mxy_lock_take(&fb->rlock);
    mxy_ctx *r = fb->rhead;
    if (r) {
        __atomic_store_n(&fb->rhead, r->next, __ATOMIC_SEQ_CST);
        if (!r->next) fb->rtail = NULL;
    }
    mxy_lock_give(&fb->rlock);
    if (!r) return 0;
    fb->held--;
    mxy_ctx *me = fb->cur;
    me->next = fb->spares;
    fb->spares = me;
    if (++fb->nspares > MXY_FIBER_KEEP) mxy_fibers_trim(fb, me);
    mxy_fiber_switch(fb, r);
    return 1;
}

/* puts c in line to run on its thread: last, or with `first` ahead of the rest */
MXY_FN void mxy_fiber_queue(mxy_ctx *c, int first) {
    mxy_fibers *fb = c->home;
    mxy_lock_take(&fb->rlock);
    if (first) {
        c->next = fb->rhead;
        if (!fb->rtail) fb->rtail = c;
        __atomic_store_n(&fb->rhead, c, __ATOMIC_SEQ_CST);
    } else {
        c->next = NULL;
        if (fb->rtail) fb->rtail->next = c;
        else __atomic_store_n(&fb->rhead, c, __ATOMIC_SEQ_CST);
        fb->rtail = c;
    }
    mxy_lock_give(&fb->rlock);
}

MXY_FN void mxy_fiber_ready(mxy_ctx *c) {
    mxy_fibers *fb = c->home;
    mxy_fiber_queue(c, 0);
    if (__atomic_load_n(&fb->napping, __ATOMIC_SEQ_CST) || __atomic_load_n(&fb->watched, __ATOMIC_SEQ_CST)) {
        if (fb->wake) fb->wake(fb);
        else mxy_pool_nudge(fb);
    }
}

/* timed parks of fibers: one thread keeps the deadlines, in order, and wakes
   each parker whose time is up. Deadlines mostly arrive in order, so a new
   one is placed by walking back from the latest */
typedef struct mxy_timer {
    double at;
    mxy_parker *p;
    int linked;
    struct mxy_timer *next, *prev;
} mxy_timer;

static struct {
    int state; /* 0 not started, 1 starting, 2 running */
    mxy_lock lock;
    mxy_cond cond;
    mxy_timer *head, *tail;
} mxy_timers;

/* with mxy_timers.lock held */
MXY_FN void mxy_timer_unlink(mxy_timer *t) {
    if (t->prev) t->prev->next = t->next;
    else mxy_timers.head = t->next;
    if (t->next) t->next->prev = t->prev;
    else mxy_timers.tail = t->prev;
    t->linked = 0;
}

/* with mxy_timers.lock held */
MXY_FN void mxy_timer_link(mxy_timer *t) {
    mxy_timer *after = mxy_timers.tail;
    while (after && after->at > t->at) after = after->prev;
    t->prev = after;
    t->next = after ? after->next : mxy_timers.head;
    if (t->next) t->next->prev = t;
    else mxy_timers.tail = t;
    if (after) after->next = t;
    else mxy_timers.head = t;
    t->linked = 1;
}

static MXY_THREAD_FN mxy_timer_main(void *arg) {
    (void)arg;
    mxy_lock_take(&mxy_timers.lock);
    for (;;) {
        mxy_timer *t = mxy_timers.head;
        if (!t) {
            mxy_cond_wait(&mxy_timers.cond, &mxy_timers.lock);
            continue;
        }
        double left = t->at - mxy_now_ms();
        if (left > 0) {
            mxy_cond_wait_ms(&mxy_timers.cond, &mxy_timers.lock, (int64_t)left + 1);
            continue;
        }
        mxy_timer_unlink(t);
        mxy_lock_take(&t->p->lock);
        mxy_park_wake(t->p);
        mxy_lock_give(&t->p->lock);
    }
    return MXY_THREAD_END;
}

MXY_FN void mxy_timers_start(void) {
    if (__atomic_load_n(&mxy_timers.state, __ATOMIC_ACQUIRE) == 2) return;
    int s = 0;
    if (__atomic_compare_exchange_n(&mxy_timers.state, &s, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        mxy_lock_init(&mxy_timers.lock);
        mxy_cond_init(&mxy_timers.cond);
        if (mxy_thread_spawn(mxy_timer_main, NULL, (size_t)256 << 10) != 0) mxy_panic(NULL, "cannot start the timer thread");
        __atomic_store_n(&mxy_timers.state, 2, __ATOMIC_RELEASE);
        return;
    }
    while (__atomic_load_n(&mxy_timers.state, __ATOMIC_ACQUIRE) != 2) mxy_yield();
}
#endif

/* the running code parks by switching its fiber: a task on a fiber that holds no lock */
MXY_INLINE int mxy_on_fiber(void) { return mxy_my_parker && mxy_my_parker->ctx && !mxy_my_parker->holds; }

/* with p->lock held: sleep until woken. Wakeups can be spurious, so callers loop */
MXY_FN void mxy_park(mxy_parker *p) {
#ifdef MXY_FIBERS
    if (p->ctx && !p->holds) {
        p->asleep = 1;
        mxy_lock_give(&p->lock);
        mxy_fiber_suspend(p->ctx->home);
        mxy_lock_take(&p->lock);
        return;
    }
#endif
    mxy_cond_wait(&p->cond, &p->lock);
}

/* mxy_park until about mxy_now_ms() reaches `at`. A fiber's timer is due at
   `at` itself, so parks that end in the order their deadlines fall resume in
   that order; a deadline rounded to whole milliseconds again on each park
   could land a millisecond late and behind one set after it */
MXY_FN void mxy_park_until(mxy_parker *p, double at) {
#ifdef MXY_FIBERS
    if (p->ctx && !p->holds) {
        mxy_timer t = {at, p, 0, NULL, NULL};
        mxy_timers_start();
        p->asleep = 1;
        mxy_lock_give(&p->lock);
        mxy_lock_take(&mxy_timers.lock);
        mxy_timer_link(&t);
        if (mxy_timers.head == &t) mxy_cond_wake_one(&mxy_timers.cond);
        mxy_lock_give(&mxy_timers.lock);
        mxy_fiber_suspend(p->ctx->home);
        mxy_lock_take(&mxy_timers.lock);
        if (t.linked) mxy_timer_unlink(&t);
        mxy_lock_give(&mxy_timers.lock);
        mxy_lock_take(&p->lock);
        return;
    }
#endif
    double left = at - mxy_now_ms();
    mxy_cond_wait_ms(&p->cond, &p->lock, left > 0 ? (int64_t)left + 1 : 0);
}

/* mxy_park for at most about `ms` milliseconds */
MXY_FN void mxy_park_ms(mxy_parker *p, int64_t ms) { mxy_park_until(p, mxy_now_ms() + (double)ms); }

/* with p->lock held: wake whoever sleeps on p */
MXY_FN void mxy_park_wake(mxy_parker *p) {
#ifdef MXY_FIBERS
    /* a fiber that holds a lock sleeps on the condition instead */
    if (p->ctx && p->asleep) {
        p->asleep = 0;
        mxy_fiber_ready(p->ctx);
        return;
    }
#endif
    mxy_cond_wake_all(&p->cond);
}
#endif
