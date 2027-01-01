/* Optional out-of-line memory operations for x64 Windows COFF objects. */
#if !defined(_WIN64) || !defined(_M_X64)
#error This file requires Windows x64
#endif

_Static_assert(sizeof(void *) == 8 && sizeof(long long) == 8, "Win64 pointer widths");

long long _InterlockedExchange64(volatile long long *p, long long value) {
    return __atomic_exchange_n(p, value, __ATOMIC_SEQ_CST);
}

void *_InterlockedExchangePointer(void *volatile *p, void *value) {
    return __atomic_exchange_n(p, value, __ATOMIC_SEQ_CST);
}

void __stosb(unsigned char *dst, unsigned char value, unsigned long long count) {
    volatile unsigned char *p = dst;
    for (unsigned long long i = 0; i < count; ++i) p[i] = value;
}
