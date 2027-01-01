#include <math.h>

int main() {
    volatile long double input = -3.25L;
    long double x = input;
    int exponent = 0;
    long double integer = 0;
    if (scalbnl(x, 2) != -13.L || scalblnl(x, -1) != -1.625L) return 1;
    if (ldexpl(x, -2) != -0.8125L) return 2;
    if (frexpl(x, &exponent) != -0.8125L || exponent != 2) return 3;
    if (modfl(x, &integer) != -0.25L || integer != -3.L) return 4;
    if (copysignl(x, 0.L) != 3.25L || copysignl(x, -0.L) != x) return 5;
    long double next = nextafterl(x, 0.L);
    if (!(next > x && next < -3.L) || nextafterl(next, x) != x) return 6;
#ifdef _WIN64
    static_assert(sizeof(long double) == sizeof(double));
    if (next != -0x1.9ffffffffffffp+1L) return 7;
#endif
    return 0;
}
