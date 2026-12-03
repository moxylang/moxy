/* moxy runtime: memory faults. A program's main installs handlers for SIGSEGV
   and SIGBUS that report the fault like a panic (exit 101) instead of dying
   with a bare signal. They run on their own stack so a stack overflow is
   reported too. On Windows an unhandled-exception filter does the same for
   access violations and stack overflows. Libraries never install them; the
   host program owns its signals. */
#if (defined(_WIN32))
#define MXY_WIN_ACCESS_VIOLATION 0xc0000005UL
#define MXY_WIN_IN_PAGE_ERROR 0xc0000006UL
#define MXY_WIN_STACK_OVERFLOW 0xc00000fdUL
#endif
#if !(defined(_WIN32))
#if (defined(__unix__) || defined(__APPLE__))
#include <signal.h>
#include <sys/resource.h>
#include <unistd.h>
#endif
#endif
#if (defined(_WIN32))
typedef struct mxy_win_exception mxy_win_exception;
typedef struct mxy_win_exception_ptrs mxy_win_exception_ptrs;
struct mxy_win_exception {
    unsigned long code;
    unsigned long flags;
    void *next;
    void *address;
    unsigned long nparams;
    uintptr_t info[15];
};
struct mxy_win_exception_ptrs {
    mxy_win_exception *record;
    void *context;
};
#endif
MXY_FN void mxy_fault_hex(char *out, uintptr_t v) {
    char tmp[(2 * sizeof(v))];
    int n = 0;
    do {
        (tmp[(n++)] = "0123456789abcdef"[(v & 15)]);
        (v >>= 4);
    } while (v);
    ((*(out++)) = '0');
    ((*(out++)) = 'x');
    while (n) {
        ((*(out++)) = tmp[(--n)]);
    }
    ((*out) = '\0');
}

#if (defined(_WIN32))
MXY_FN void mxy_fault_put(const char *s) {
    _write(2, s, ((unsigned int)strlen(s)));
}

MXY_FN long __stdcall mxy_on_exception(struct _EXCEPTION_POINTERS *ptrs) {
    mxy_win_exception *e = ((mxy_win_exception_ptrs *)ptrs)->record;
    if (e->code == MXY_WIN_STACK_OVERFLOW) {
        fflush(stdout);
        mxy_fault_put("panic: stack overflow");
    } else
        if ((e->code == MXY_WIN_ACCESS_VIOLATION) || (e->code == MXY_WIN_IN_PAGE_ERROR)) {
            fflush(stdout);
            uintptr_t addr = ((e->nparams >= 2) ? e->info[1] : 0);
#ifdef MXY_GATES
            const char *gate = mxy_gate_fault(addr);
#else
            const char *gate = NULL;
#endif
            if (gate) {
                mxy_fault_put("panic: a value from the gate at ");
                mxy_fault_put(gate);
                mxy_fault_put(" was used after the gate closed; it escaped without being copied out");
            } else {
                char hex[((2 + (2 * sizeof(uintptr_t))) + 1)];
                mxy_fault_hex(hex, addr);
                mxy_fault_put("panic: null or invalid memory access (address ");
                mxy_fault_put(hex);
                mxy_fault_put(")");
            }
        } else {
            return 0;
        }
    const char *here = mxy_here;
    if (here) {
        mxy_fault_put("\n  at ");
        mxy_fault_put(here);
    }
    mxy_fault_put("\n");
    _exit(101);
}

MXY_FN void mxy_catch_faults(void) {
    unsigned long guarantee = (1u << 15);
    SetThreadStackGuarantee((&guarantee));
    SetUnhandledExceptionFilter(mxy_on_exception);
}

#endif
#if !(defined(_WIN32))
#if (defined(__unix__) || defined(__APPLE__))
static char *mxy_stack_top __attribute__((unused));
static size_t mxy_stack_size __attribute__((unused));
MXY_FN void mxy_fault_put(const char *s) {
    size_t n = strlen(s);
    while (n) {
        ssize_t w = write(2, s, n);
        if (w <= 0) return;
        (s += w);
        (n -= ((size_t)w));
    }
}

MXY_FN int mxy_fault_in_stack_guard(uintptr_t addr) {
    if ((!mxy_stack_top) || (!mxy_stack_size)) return 0;
    uintptr_t top = ((uintptr_t)mxy_stack_top);
    uintptr_t slack = (1u << 20);
    return (((addr < top) && ((top - addr) <= (mxy_stack_size + slack))) && (((top - addr) + slack) >= mxy_stack_size));
}

MXY_FN void mxy_on_fault(int sig, siginfo_t *info, void *uctx) {
    ((void)sig);
    ((void)uctx);
    if (ftrylockfile(stdout) == 0) {
        fflush(stdout);
        funlockfile(stdout);
    }
    uintptr_t addr = ((uintptr_t)info->si_addr);
    char hex[((2 + (2 * sizeof(uintptr_t))) + 1)];
    mxy_fault_hex(hex, addr);
#ifdef MXY_GATES
    const char *gate = mxy_gate_fault(addr);
#else
    const char *gate = NULL;
#endif
    if (mxy_fault_in_stack_guard(addr)) {
        mxy_fault_put("panic: stack overflow");
    } else
        if (gate) {
            mxy_fault_put("panic: a value from the gate at ");
            mxy_fault_put(gate);
            mxy_fault_put(" was used after the gate closed; it escaped without being copied out");
        } else {
            mxy_fault_put("panic: null or invalid memory access (address ");
            mxy_fault_put(hex);
            mxy_fault_put(")");
        }
    const char *here = mxy_here;
    if (here) {
        mxy_fault_put("\n  at ");
        mxy_fault_put(here);
    }
    mxy_fault_put("\n");
    _exit(101);
}

MXY_FN void mxy_catch_faults(void) {
    static char altstack[65536];
    char here;
    struct rlimit rl;
    (mxy_stack_top = (&here));
    if ((getrlimit(RLIMIT_STACK, (&rl)) == 0) && (rl.rlim_cur != RLIM_INFINITY)) (mxy_stack_size = ((size_t)rl.rlim_cur));
    struct sigaction sa;
    memset((&sa), 0, sizeof(sa));
    (sa.sa_sigaction = mxy_on_fault);
    (sa.sa_flags = SA_SIGINFO);
#ifdef SA_ONSTACK
    stack_t ss;
    memset((&ss), 0, sizeof(ss));
    (ss.ss_sp = altstack);
    (ss.ss_size = sizeof(altstack));
    if (sigaltstack((&ss), NULL) == 0) (sa.sa_flags |= SA_ONSTACK);
#else
    ((void)altstack);
#endif
    sigemptyset((&sa.sa_mask));
    sigaction(SIGSEGV, (&sa), NULL);
    sigaction(SIGBUS, (&sa), NULL);
}

#endif
#if !(defined(__unix__) || defined(__APPLE__))
MXY_FN void mxy_catch_faults(void) {
}

#endif
#endif
