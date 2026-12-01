/* moxy runtime: panics caught at a boundary.

   An actor message, a spawn block and a chunk of a parallel loop run inside
   a boundary (mxy_caught_run). A panic there (mxy_panic, a failed assert)
   doesn't end the program: it unwinds to the boundary with longjmp, and the
   boundary reports it as a failure of that piece of work. Anywhere else a
   panic stays fatal.

   longjmp skips the frames between: their defers don't run and what their
   locals held isn't released, so memory the failed work allocated leaks.
   What the runtime itself tracks per thread is put back before the jump,
   while the abandoned frames are still intact: gates opened inside the
   boundary are closed, and the drop and share worklists are reset. A lock
   held inside the boundary (lock (x) { ... }, std/sync) can't be given back
   safely, since another thread may be waiting on what it guards: a panic
   there stays fatal, with a note saying so.

   The boundary in force is per context (fiber.h saves it with the rest of
   the running code's thread-locals), so a message that waits and resumes
   keeps its own. A task run in place by an await, and an async call, start
   with none: a panic in them is fatal, as everywhere outside a boundary. */
#ifdef MXY_THREADS
#include <setjmp.h>

#ifdef _WIN32
#define MXY_SETJMP(b) setjmp(b)
#define MXY_LONGJMP(b) longjmp(b, 1)
#else
/* without saving the signal mask, which costs a system call on some systems */
#define MXY_SETJMP(b) _setjmp(b)
#define MXY_LONGJMP(b) _longjmp(b, 1)
#endif

typedef struct mxy_catch {
    jmp_buf jb;
    struct mxy_catch *prev;
    int holds;           /* locks held when the boundary was set */
#ifdef MXY_GATES
    mxy_gate *gate;      /* the innermost gate open then */
#endif
    mxy_future *task;
    const char *why;
    char **msg;          /* where the panic leaves its text */
} mxy_catch;

/* gives back what the abandoned frames held of this thread's runtime state.
   Runs on the panicking stack, before the jump, so gate records in those
   frames are still there to close */
MXY_FN void mxy_catch_unwind(mxy_catch *c) {
#ifdef MXY_GATES
    while (mxy_gate_top && mxy_gate_top != c->gate) {
        mxy_gate *g = mxy_gate_top;
        if (g->arena) mxy_arena_leave(g);
        else mxy_gate_close(g);
    }
#endif
    /* a drop or a share walk cut short: what was left on its list leaks */
    mxy_dropping.base = NULL;
    mxy_dropping.len = 0;
    mxy_sharing.base = NULL;
    mxy_sharing.len = 0;
    mxy_share_why = c->why;
    mxy_cur_task = c->task;
}

/* called by mxy_panic and mxy_assert_fail with the panic's text and place:
   jumps to the boundary, or returns when there is none (the panic is fatal) */
MXY_FN void mxy_catch_panic(const char *where, const char *msg) {
    mxy_catch *c = (mxy_catch *)mxy_catching;
    if (!c) return;
    mxy_parker *p = mxy_my_parker;
    if (p && p->holds > c->holds) {
        fflush(stdout);
        fputs("note: this panic happened while holding a lock, so it ends the program even inside an actor "
              "message, a spawn block or a parallel loop\n",
              stderr);
        return;
    }
    /* a panic while unwinding goes to the boundary outside this one */
    mxy_catching = c->prev;
    __atomic_fetch_add(&mxy_caught, 1, __ATOMIC_RELAXED);
    mxy_catch_unwind(c);
    size_t n = strlen(msg) + (where ? strlen(where) + 8 : 0) + 1;
    char *text = (char *)malloc(n);
    if (text) snprintf(text, n, where ? "%s\n  at %s" : "%s", msg, where);
    *c->msg = text;
    MXY_LONGJMP(c->jb);
}

/* run(args, out) inside a boundary: NULL, or the text of the panic that ended
   it (malloc'd, with its location). Only the arguments and the volatile
   result are read after a jump */
MXY_FN char *mxy_caught_run(void (*run)(void *, void *), void *args, void *out) {
    char *volatile msg = NULL;
    mxy_catch c;
    c.prev = (mxy_catch *)mxy_catching;
    c.holds = mxy_parker_self()->holds;
#ifdef MXY_GATES
    c.gate = mxy_gate_top;
#endif
    c.task = mxy_cur_task;
    c.why = mxy_share_why;
    c.msg = (char **)&msg;
    if (MXY_SETJMP(c.jb) == 0) {
        mxy_catching = &c;
        run(args, out);
        mxy_catching = c.prev;
    }
    return msg;
}

/* a boundary's failure, raised again where its result is wanted */
MXY_FN MXY_NORETURN void mxy_repanic(const char *failed, const char *what, const char *loc) {
    mxy_panic(loc, "%s\n  in %s", failed, what);
}
#endif
