/* the soak workloads' view of themselves: task stacks mapped by the runtime.
   Memory, descriptors and threads are sampled from outside (bench/soak.mxys) */
#ifndef SOAK_STATS_H
#define SOAK_STATS_H
#include <stdint.h>

#ifdef MXY_FIBERS
static long soak_stacks(void) { return (long)mxy_fiber_stacks(); }
#else
static long soak_stacks(void) { return -1; }
#endif

#endif
