/* Small out-of-line implementations for x64 SDK calls emitted by the COFF compiler. */
#if !defined(_WIN64) || !defined(_M_X64)
#error This file requires Windows x64
#endif

_Static_assert(sizeof(long) == 4 && sizeof(long long) == 8, "Win64 integer widths");

long _InterlockedExchange(volatile long *p, long value) {
    return __atomic_exchange_n(p, value, __ATOMIC_SEQ_CST);
}

long _InterlockedCompareExchange(volatile long *p, long value, long expected) {
    __atomic_compare_exchange_n(p, &expected, value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}

long long _InterlockedCompareExchange64(volatile long long *p, long long value, long long expected) {
    __atomic_compare_exchange_n(p, &expected, value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}

void *_InterlockedCompareExchangePointer(void *volatile *p, void *value, void *expected) {
    __atomic_compare_exchange_n(p, &expected, value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}

long _InterlockedAnd(volatile long *p, long mask) {
    return __atomic_fetch_and(p, mask, __ATOMIC_SEQ_CST);
}

long long _InterlockedAnd64(volatile long long *p, long long mask) {
    return __atomic_fetch_and(p, mask, __ATOMIC_SEQ_CST);
}

long _InterlockedOr(volatile long *p, long mask) {
    return __atomic_fetch_or(p, mask, __ATOMIC_SEQ_CST);
}

long long _InterlockedOr64(volatile long long *p, long long mask) {
    return __atomic_fetch_or(p, mask, __ATOMIC_SEQ_CST);
}

long _InterlockedExchangeAdd(volatile long *p, long value) {
    return __atomic_fetch_add(p, value, __ATOMIC_SEQ_CST);
}

long _InterlockedIncrement(volatile long *p) {
    return __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST);
}

long _InterlockedDecrement(volatile long *p) {
    return __atomic_sub_fetch(p, 1, __ATOMIC_SEQ_CST);
}

unsigned long long __readgsqword(unsigned long offset) {
    unsigned long long value;
    __asm__ volatile ("movq %%gs:(%1), %0" : "=r"(value) : "r"((unsigned long long)offset) : "memory");
    return value;
}

float roundf(float);
float __roundf(float x) { return roundf(x); }
