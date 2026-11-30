/* wasm32-wasi has no setjmp without the exception-handling proposal. The
   playground never installs a recovery point (diag_set_recover), so errors
   exit instead of jumping, and longjmp is unreachable. */
#ifndef MOXY_PLAYGROUND_SETJMP_H
#define MOXY_PLAYGROUND_SETJMP_H

#include <stdlib.h>

typedef int jmp_buf[1];

#define setjmp(jb) 0

static inline _Noreturn void longjmp(jmp_buf jb, int v) {
    (void)jb;
    (void)v;
    abort();
}

#endif
