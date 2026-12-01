/* moxy runtime: Windows. The few Win32 functions the runtime needs, declared
   here instead of including <windows.h>, whose macros (min, max, near, far,
   DELETE, ERROR, IN, OUT, ...) would collide with ordinary Moxy names. The
   declarations match the SDK's exactly, so a program that includes
   <windows.h> itself still compiles (mingw-w64 declares the SRW lock
   functions without dllimport, so they are declared that way here too). */
#ifdef _WIN32
#include <io.h>
#include <process.h>

#define MXY_WINIMPORT __declspec(dllimport)

struct _RTL_SRWLOCK;
struct _RTL_CONDITION_VARIABLE;
struct _EXCEPTION_POINTERS;
union _LARGE_INTEGER;
typedef long(__stdcall *mxy_win_filter)(struct _EXCEPTION_POINTERS *);

MXY_WINIMPORT unsigned long __stdcall WaitForSingleObject(void *handle, unsigned long ms);
MXY_WINIMPORT int __stdcall CloseHandle(void *handle);
void __stdcall AcquireSRWLockExclusive(struct _RTL_SRWLOCK *lock);
void __stdcall ReleaseSRWLockExclusive(struct _RTL_SRWLOCK *lock);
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

#define MXY_WIN_INFINITE 0xffffffffUL

/* milliseconds from the performance counter (std/time monotonic_ms) */
MXY_FN double mxy_win_monotonic_ms(void) {
    long long freq = 0, now = 0;
    QueryPerformanceFrequency((union _LARGE_INTEGER *)&freq);
    QueryPerformanceCounter((union _LARGE_INTEGER *)&now);
    return freq ? (double)now * 1000.0 / (double)freq : 0.0;
}

MXY_FN void mxy_win_sleep_ms(long ms) { Sleep(ms > 0 ? (unsigned long)ms : 0); }
#endif
