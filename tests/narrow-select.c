// Compare with an independent C compiler. Test signed and unsigned 8/16 bit reductions.
// Also compile as C++ with -DTEST_STD_MAX to exercise reference selection.
#ifdef TEST_STD_MAX
#include <algorithm>
#define GREATER(a,b) std::max(a,b)
#else
#define GREATER(a,b) ((a) > (b) ? (a) : (b))
#endif

#define NOINLINE __attribute__((noinline))
#define PEAK(name, T) \
    static NOINLINE int name(const T* p, int n) { \
        T best = p[0]; \
        for (int i = 1; i < n; ++i) best = GREATER(best, p[i]); \
        return best; \
    }

PEAK(peak_s8, signed char)
PEAK(peak_u8, unsigned char)
PEAK(peak_s16, short)
PEAK(peak_u16, unsigned short)

// Do not discard the final narrowing if one edge brings in a wider value.
static NOINLINE int mixed(const short* p, int n, int wide, int which) {
    int value = p[0];
    for (int i = 1; i < n; ++i)
        value = i == which ? wide : value < p[i] ? p[i] : value;
    return (short)value;
}
static NOINLINE int masked(unsigned a, unsigned b, int pick) {
    return (signed char)(pick ? (a & 255) : (b & 127));
}
static int signed_low(unsigned x, unsigned half) {
    return (int)(x & (2 * half - 1)) - ((x & half) ? (int)(2 * half) : 0);
}

// Exercise equal addresses, opposite signedness and a write after the first read.
static NOINLINE int opposite(const unsigned char* a, const unsigned char* b) {
    unsigned x = *a, y = *b;
    return *(const signed char*)(x > y ? a : b);
}
static NOINLINE void update(short* slot, short value) {
    *slot = value;
}
static NOINLINE int changed(short* a, short* b, short* slot, int value, int call) {
    int x = *a, y = *b;
    short* pick = x > y ? a : b;
    if (call) update(slot, (short)value);
    else *slot = (short)value;
    return *pick;
}
static NOINLINE int branch(const unsigned short* a, const unsigned short* b, int take) {
    const unsigned short* pick;
    if (take) {
        if (*a < 10) return -1;
        pick = a;
    } else {
        if (*b < 20) return -2;
        pick = b;
    }
    return *pick;
}

int main(void) {
    signed char s8[129];
    unsigned char u8[129];
    short s16[129];
    unsigned short u16[129];
    unsigned seed = 0x4abc7983u;
    const unsigned limits[] = {0, 1, 127, 128, 255, 256, 32767, 32768, 65535, 65536, 0x7fffffffu, 0x80000000u};
    for (int k = 0; k < 128; ++k) {
        int a = -128, b = 0, c = -32768, d = 0;
        for (int i = 0; i < 129; ++i) {
            seed = seed * 1664525u + 1013904223u;
            unsigned x = i == 0 ? limits[k % 12] : seed >> 10;
            int sa = signed_low(x, 128), sc = signed_low(x, 32768);
            int ub = (int)(x & 255), ud = (int)(x & 65535);
            s8[i] = (signed char)sa;
            u8[i] = (unsigned char)ub;
            s16[i] = (short)sc;
            u16[i] = (unsigned short)ud;
            if (sa > a) a = sa;
            if (ub > b) b = ub;
            if (sc > c) c = sc;
            if (ud > d) d = ud;
            if (peak_s8(s8, i + 1) != a) return 1;
            if (peak_u8(u8, i + 1) != b) return 2;
            if (peak_s16(s16, i + 1) != c) return 3;
            if (peak_u16(u16, i + 1) != d) return 4;
            if (masked(x, seed, i & 1) != ((i & 1) ? sa : (int)(seed & 127))) return 5;
        }
        int wide = (int)limits[k % 12];
        for (int which = 1; which <= 129; ++which) {
            int expected = s16[0];
            for (int j = 1; j < 129; ++j) {
                if (which == j) expected = wide;
                else if (s16[j] > expected) expected = s16[j];
            }
            if (mixed(s16, 129, wide, which) != signed_low((unsigned)expected, 32768)) return 6;
        }
    }
    for (unsigned i = 0; i < 65536; ++i) {
        unsigned char x = (unsigned char)i, y = (unsigned char)(i >> 8);
        if (opposite(&x, &y) != signed_low(x > y ? x : y, 128)) return 7;
        unsigned short lhs = (unsigned short)i, rhs = (unsigned short)(65535 - i);
        if (branch(&lhs, &rhs, 1) != (lhs < 10 ? -1 : (int)lhs)) return 8;
        if (branch(&lhs, &rhs, 0) != (rhs < 20 ? -2 : (int)rhs)) return 9;
        for (int path = 0; path < 4; ++path) {
            short a = (short)i, b = (short)(65535 - i);
            int hit = (a > b) == ((path & 1) != 0);
            int value = (int)i + 32768;
            int expected = hit ? signed_low((unsigned)value, 32768) : a > b ? a : b;
            if (changed(&a, &b, path & 1 ? &a : &b, value, path & 2) != expected) return 10;
        }
    }
    return 0;
}
