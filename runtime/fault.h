/* moxy runtime: memory faults. A program's main installs handlers for SIGSEGV
   and SIGBUS that report the fault like a panic (exit 101) instead of dying
   with a bare signal. They run on their own stack so a stack overflow is
   reported too. Libraries never install them; the host program owns its
   signals. */
#if defined(__unix__) || defined(__APPLE__)
#include <signal.h>
#include <sys/resource.h>
#include <unistd.h>

static char *mxy_stack_top __attribute__((unused));
static size_t mxy_stack_size __attribute__((unused));

MXY_FN void mxy_fault_put(const char *s) {
    size_t n = strlen(s);
    while (n) {
        ssize_t w = write(2, s, n);
        if (w <= 0) return;
        s += w;
        n -= (size_t)w;
    }
}

MXY_FN void mxy_fault_hex(char *out, uintptr_t v) {
    char tmp[2 * sizeof(v)];
    int n = 0;
    do {
        tmp[n++] = "0123456789abcdef"[v & 15];
        v >>= 4;
    } while (v);
    *out++ = '0';
    *out++ = 'x';
    while (n) *out++ = tmp[--n];
    *out = '\0';
}

/* the main thread's stack grows down from mxy_stack_top; a fault just past its
   limit is an overflow, not a bad pointer */
MXY_FN int mxy_fault_in_stack_guard(uintptr_t addr) {
    if (!mxy_stack_top || !mxy_stack_size) return 0;
    uintptr_t top = (uintptr_t)mxy_stack_top;
    uintptr_t slack = 1u << 20;
    return addr < top && top - addr <= mxy_stack_size + slack && top - addr + slack >= mxy_stack_size;
}

MXY_FN void mxy_on_fault(int sig, siginfo_t *info, void *uctx) {
    (void)sig;
    (void)uctx;
    if (ftrylockfile(stdout) == 0) {
        fflush(stdout);
        funlockfile(stdout);
    }
    uintptr_t addr = (uintptr_t)info->si_addr;
    char hex[2 + 2 * sizeof(uintptr_t) + 1];
    mxy_fault_hex(hex, addr);
    if (mxy_fault_in_stack_guard(addr)) {
        mxy_fault_put("panic: stack overflow");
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
    static char altstack[1 << 16];
    char here;
    struct rlimit rl;
    mxy_stack_top = &here;
    if (getrlimit(RLIMIT_STACK, &rl) == 0 && rl.rlim_cur != RLIM_INFINITY) mxy_stack_size = (size_t)rl.rlim_cur;
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = mxy_on_fault;
    sa.sa_flags = SA_SIGINFO;
#ifdef SA_ONSTACK
    stack_t ss;
    memset(&ss, 0, sizeof(ss));
    ss.ss_sp = altstack;
    ss.ss_size = sizeof(altstack);
    if (sigaltstack(&ss, NULL) == 0) sa.sa_flags |= SA_ONSTACK;
#else
    (void)altstack;
#endif
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
}
#else
MXY_FN void mxy_catch_faults(void) {}
#endif
