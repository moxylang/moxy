/* moxy runtime: threads, locks, condition variables and parkers, over
   pthreads or Win32 (threads from _beginthreadex, SRW locks and condition
   variables, both valid when zeroed). Only programs that start threads
   compile any of this. */
#ifdef MXY_THREADS
#ifdef _WIN32
typedef struct { void *p; } mxy_lock;
typedef struct { void *p; } mxy_cond;
#define MXY_THREAD_FN unsigned __stdcall
#define MXY_THREAD_END 0

MXY_INLINE void mxy_lock_init(mxy_lock *l) { l->p = NULL; }
MXY_INLINE void mxy_lock_free(mxy_lock *l) { (void)l; }
MXY_INLINE void mxy_lock_take(mxy_lock *l) { AcquireSRWLockExclusive((struct _RTL_SRWLOCK *)l); }
MXY_INLINE void mxy_lock_give(mxy_lock *l) { ReleaseSRWLockExclusive((struct _RTL_SRWLOCK *)l); }
MXY_INLINE int mxy_lock_try(mxy_lock *l) { return TryAcquireSRWLockExclusive((struct _RTL_SRWLOCK *)l) != 0; }
MXY_INLINE void mxy_cond_init(mxy_cond *c) { c->p = NULL; }
MXY_INLINE void mxy_cond_wait(mxy_cond *c, mxy_lock *l) {
    SleepConditionVariableSRW((struct _RTL_CONDITION_VARIABLE *)c, (struct _RTL_SRWLOCK *)l, MXY_WIN_INFINITE, 0);
}
MXY_INLINE void mxy_cond_wait_ms(mxy_cond *c, mxy_lock *l, int64_t ms) {
    SleepConditionVariableSRW((struct _RTL_CONDITION_VARIABLE *)c, (struct _RTL_SRWLOCK *)l,
                              ms > 0x7fffffff ? 0x7fffffffUL : (unsigned long)ms, 0);
}
MXY_INLINE void mxy_cond_wake_one(mxy_cond *c) { WakeConditionVariable((struct _RTL_CONDITION_VARIABLE *)c); }
MXY_INLINE void mxy_cond_wake_all(mxy_cond *c) { WakeAllConditionVariable((struct _RTL_CONDITION_VARIABLE *)c); }

/* a detached thread with `stack` bytes of stack; 0 when it started */
MXY_FN int mxy_thread_spawn(unsigned(__stdcall *fn)(void *), void *arg, size_t stack) {
    uintptr_t t = _beginthreadex(NULL, (unsigned)stack, fn, arg, 0, NULL);
    if (!t) return -1;
    CloseHandle((void *)t);
    return 0;
}

MXY_FN int mxy_cpu_count(void) { return (int)GetActiveProcessorCount(0xffff); }
MXY_INLINE void mxy_yield(void) { Sleep(0); }
MXY_INLINE double mxy_now_ms(void) { return mxy_win_monotonic_ms(); }
#else
#include <sched.h>
#include <time.h>
#include <unistd.h>

typedef pthread_mutex_t mxy_lock;
typedef pthread_cond_t mxy_cond;
#define MXY_THREAD_FN void *
#define MXY_THREAD_END NULL

MXY_INLINE void mxy_lock_init(mxy_lock *l) { pthread_mutex_init(l, NULL); }
MXY_INLINE void mxy_lock_free(mxy_lock *l) { pthread_mutex_destroy(l); }
MXY_INLINE void mxy_lock_take(mxy_lock *l) { pthread_mutex_lock(l); }
MXY_INLINE void mxy_lock_give(mxy_lock *l) { pthread_mutex_unlock(l); }
MXY_INLINE int mxy_lock_try(mxy_lock *l) { return pthread_mutex_trylock(l) == 0; }
MXY_INLINE void mxy_cond_init(mxy_cond *c) { pthread_cond_init(c, NULL); }
MXY_INLINE void mxy_cond_wait(mxy_cond *c, mxy_lock *l) { pthread_cond_wait(c, l); }
MXY_INLINE void mxy_cond_wait_ms(mxy_cond *c, mxy_lock *l, int64_t ms) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += (time_t)(ms / 1000);
    ts.tv_nsec += (long)(ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec++;
        ts.tv_nsec -= 1000000000L;
    }
    pthread_cond_timedwait(c, l, &ts);
}
MXY_INLINE void mxy_cond_wake_one(mxy_cond *c) { pthread_cond_signal(c); }
MXY_INLINE void mxy_cond_wake_all(mxy_cond *c) { pthread_cond_broadcast(c); }

MXY_FN int mxy_thread_spawn(void *(*fn)(void *), void *arg, size_t stack) {
    pthread_attr_t a;
    pthread_t t;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (stack) pthread_attr_setstacksize(&a, stack);
    int rc = pthread_create(&t, &a, fn, arg);
    pthread_attr_destroy(&a);
    return rc;
}

MXY_FN int mxy_cpu_count(void) { return (int)sysconf(_SC_NPROCESSORS_ONLN); }
MXY_INLINE void mxy_yield(void) { sched_yield(); }
MXY_INLINE double mxy_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}
#endif

/* a hint to the CPU, inside a spin loop, that this thread is waiting */
MXY_INLINE void mxy_relax(void) {
#if defined(_MSC_VER)
#elif defined(__aarch64__)
    __asm__ __volatile__("yield");
#elif defined(__x86_64__) || defined(__i386__)
    __asm__ __volatile__("pause");
#endif
}

/* Tasks run on fibers (fiber.h) where the platform allows: x86_64 and arm64
   on macOS, Linux and the BSDs, and every Windows target */
#if !defined(MXY_NO_FIBERS) && !defined(__TINYC__) &&                                                   \
    (defined(_WIN32) || ((defined(__x86_64__) || defined(__aarch64__)) && (defined(__unix__) || defined(__APPLE__))))
#define MXY_FIBERS 1
#endif

/* A parker is how a thread, or a task on a fiber, sleeps: one lock and
   condition per thread or fiber. A waiter tests its condition under the
   parker's lock and sleeps in mxy_park; whoever changes that condition does
   so first, then takes the lock and calls mxy_park_wake, so no wakeup is
   lost. A fiber's parker (ctx set) sleeps by switching its worker to other
   work instead of blocking the thread. Parkers live as long as the program. */
struct mxy_ctx;

typedef struct mxy_parker {
    mxy_lock lock;
    mxy_cond cond;
    struct mxy_ctx *ctx; /* the fiber this parker belongs to, or NULL for a thread */
    int asleep;          /* the fiber is parked; under lock */
    int holds;           /* locks the fiber holds (lock.h, std/sync): it then sleeps its thread rather than switch */
} mxy_parker;

MXY_FN void mxy_park(mxy_parker *p);
MXY_FN void mxy_park_ms(mxy_parker *p, int64_t ms);
MXY_FN void mxy_park_until(mxy_parker *p, double at);
MXY_FN void mxy_park_wake(mxy_parker *p);

static MXY_TLS mxy_parker *mxy_my_parker;

MXY_FN mxy_parker *mxy_parker_new(void) {
    mxy_parker *p = (mxy_parker *)mxy_zalloc(sizeof(mxy_parker));
    mxy_lock_init(&p->lock);
    mxy_cond_init(&p->cond);
    return p;
}

MXY_INLINE mxy_parker *mxy_parker_self(void) {
    if (!mxy_my_parker) mxy_my_parker = mxy_parker_new();
    return mxy_my_parker;
}

MXY_FN void mxy_unpark(mxy_parker *p) {
    mxy_lock_take(&p->lock);
    mxy_park_wake(p);
    mxy_lock_give(&p->lock);
}
#endif
