/* moxy runtime: Windows. The few Win32 functions the runtime needs, declared
   here instead of including <windows.h>, whose macros (min, max, near, far,
   DELETE, ERROR, IN, OUT, ...) would collide with ordinary Moxy names. The
   declarations match the SDK's exactly, so a program that includes
   <windows.h> itself still compiles (mingw-w64 declares the SRW lock
   functions without dllimport, so they are declared that way here too).
   The three C runtime functions it calls are declared the same way: <io.h> and
   <process.h> would also declare open, read, write, close, access, getpid and
   the like, and a program could not use those names for its own functions. */
#ifdef _WIN32
#define MXY_WINIMPORT __declspec(dllimport)

MXY_WINIMPORT int __cdecl _write(int fd, const void *buf, unsigned int n);
MXY_WINIMPORT uintptr_t __cdecl _beginthreadex(void *security, unsigned stack, unsigned(__stdcall *start)(void *),
                                               void *arg, unsigned flags, unsigned *id);
MXY_WINIMPORT intptr_t __cdecl _spawnl(int mode, const char *path, const char *arg, ...);

struct _RTL_SRWLOCK;
struct _RTL_CONDITION_VARIABLE;
struct _EXCEPTION_POINTERS;
union _LARGE_INTEGER;
typedef long(__stdcall *mxy_win_filter)(struct _EXCEPTION_POINTERS *);

MXY_WINIMPORT unsigned long __stdcall WaitForSingleObject(void *handle, unsigned long ms);
MXY_WINIMPORT int __stdcall CloseHandle(void *handle);
void __stdcall AcquireSRWLockExclusive(struct _RTL_SRWLOCK *lock);
void __stdcall ReleaseSRWLockExclusive(struct _RTL_SRWLOCK *lock);
void __stdcall AcquireSRWLockShared(struct _RTL_SRWLOCK *lock);
void __stdcall ReleaseSRWLockShared(struct _RTL_SRWLOCK *lock);
unsigned char __stdcall TryAcquireSRWLockExclusive(struct _RTL_SRWLOCK *lock);
MXY_WINIMPORT int __stdcall SleepConditionVariableSRW(struct _RTL_CONDITION_VARIABLE *cond,
                                                      struct _RTL_SRWLOCK *lock, unsigned long ms,
                                                      unsigned long flags);
MXY_WINIMPORT void __stdcall WakeConditionVariable(struct _RTL_CONDITION_VARIABLE *cond);
MXY_WINIMPORT void __stdcall WakeAllConditionVariable(struct _RTL_CONDITION_VARIABLE *cond);
MXY_WINIMPORT unsigned long __stdcall GetActiveProcessorCount(unsigned short group);
MXY_WINIMPORT mxy_win_filter __stdcall SetUnhandledExceptionFilter(mxy_win_filter filter);
MXY_WINIMPORT int __stdcall SetThreadStackGuarantee(unsigned long *bytes);
MXY_WINIMPORT int __stdcall QueryPerformanceCounter(union _LARGE_INTEGER *count);
MXY_WINIMPORT int __stdcall QueryPerformanceFrequency(union _LARGE_INTEGER *freq);
MXY_WINIMPORT void __stdcall Sleep(unsigned long ms);
MXY_WINIMPORT unsigned char __stdcall SystemFunction036(void *buffer, unsigned long size);
MXY_WINIMPORT void *__stdcall CreateFiberEx(size_t commit, size_t reserve, unsigned long flags,
                                            void(__stdcall *start)(void *), void *param);
MXY_WINIMPORT void *__stdcall ConvertThreadToFiberEx(void *param, unsigned long flags);
MXY_WINIMPORT void __stdcall SwitchToFiber(void *fiber);
MXY_WINIMPORT void __stdcall DeleteFiber(void *fiber);
MXY_WINIMPORT void *__stdcall VirtualAlloc(void *addr, size_t size, unsigned long type, unsigned long protect);
MXY_WINIMPORT int __stdcall VirtualFree(void *addr, size_t size, unsigned long type);
MXY_WINIMPORT int __stdcall VirtualProtect(void *addr, size_t size, unsigned long protect, unsigned long *old);

#define MXY_WIN_INFINITE 0xffffffffUL

/* milliseconds from the performance counter (std/time monotonic_ms) */
MXY_FN double mxy_win_monotonic_ms(void) {
    long long freq = 0, now = 0;
    QueryPerformanceFrequency((union _LARGE_INTEGER *)&freq);
    QueryPerformanceCounter((union _LARGE_INTEGER *)&now);
    return freq ? (double)now * 1000.0 / (double)freq : 0.0;
}

/* nanoseconds from the performance counter, split so the multiply cannot overflow */
MXY_FN long long mxy_win_monotonic_ns(void) {
    long long freq = 0, now = 0;
    QueryPerformanceFrequency((union _LARGE_INTEGER *)&freq);
    QueryPerformanceCounter((union _LARGE_INTEGER *)&now);
    if (!freq) return 0;
    return (now / freq) * 1000000000LL + (now % freq) * 1000000000LL / freq;
}

MXY_FN void mxy_win_sleep_ms(long ms) { Sleep(ms > 0 ? (unsigned long)ms : 0); }

/* operating-system randomness for std/rand: RtlGenRandom (SystemFunction036), which
   needs only advapi32, on the default link line of mingw and zig, unlike BCryptGenRandom */
MXY_FN int mxy_win_entropy(void *buf, unsigned long n) { return SystemFunction036(buf, n) != 0; }
#endif
