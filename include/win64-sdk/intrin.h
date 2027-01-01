/* FTLC x64 compatibility subset for the Windows SDK. Do not use for other targets. */
#ifndef FTLC_WIN64_INTRIN_H
#define FTLC_WIN64_INTRIN_H
#include <x86intrin.h>
#undef _mm_prefetch
#undef _MM_HINT_T0
#undef _MM_HINT_T2
#define _MM_HINT_T0 1
#define _MM_HINT_T2 3
static inline void _mm_prefetch(const char* p, int hint) {
    switch (hint) {
    case 0: __builtin_prefetch(p,0,0); break;
    case 1: __builtin_prefetch(p,0,3); break;
    case 2: __builtin_prefetch(p,0,2); break;
    case 3: __builtin_prefetch(p,0,1); break;
    case 6: __builtin_prefetch(p,1,2); break;
    case 7: __builtin_prefetch(p,1,3); break;
    }
}
static inline void _ReadWriteBarrier(void) { __atomic_signal_fence(__ATOMIC_SEQ_CST); }
static inline unsigned int __popcnt(unsigned int x) { return __builtin_popcount(x); }
static inline unsigned long long __popcnt64(unsigned long long x) { return __builtin_popcountll(x); }
static inline unsigned short __popcnt16(unsigned short x) { return (unsigned short)__builtin_popcount(x); }
#endif
