/* FTLC x64 compatibility subset for the Windows SDK. Do not use for other targets. */
#ifndef FTLC_WIN64_INTRIN_H
#define FTLC_WIN64_INTRIN_H
#include <x86intrin.h>
static inline void __cpuidex(int info[4], int leaf, int subleaf) {
    int a, b, c, d;
    __asm__ volatile ("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(leaf), "c"(subleaf) : "memory");
    info[0] = a;
    info[1] = b;
    info[2] = c;
    info[3] = d;
}
/* <cpuid.h> owns the five-argument GNU macro when included first. */
#ifndef __cpuid
static inline void __cpuid(int info[4], int leaf) {
    __cpuidex(info, leaf, 0);
}
#endif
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
/* Match clang-cl on x64. These constrain the compiler without a hardware fence. */
static inline void _ReadBarrier(void) { __atomic_signal_fence(__ATOMIC_SEQ_CST); }
static inline void _WriteBarrier(void) { __atomic_signal_fence(__ATOMIC_SEQ_CST); }
static inline void _ReadWriteBarrier(void) { __atomic_signal_fence(__ATOMIC_SEQ_CST); }
static inline void __faststorefence(void) { _mm_mfence(); }
static inline unsigned int __popcnt(unsigned int x) { return __builtin_popcount(x); }
static inline unsigned long long __popcnt64(unsigned long long x) { return __builtin_popcountll(x); }
static inline unsigned short __popcnt16(unsigned short x) { return (unsigned short)__builtin_popcount(x); }
#endif
