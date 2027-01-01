// MIT License, see LICENSE
#include <bit>
#include <complex>

constexpr bool small() {
    using C = std::complex<double>;
    C a(1, -3), b(4, 2);
    return a + b == C(5, -1) && a - b == C(-3, -5) &&
        a * 2.0 == C(2, -6) && 2.0 * b == C(8, 4);
}
static_assert(small());

// No binary operators. The generic implementation must use compound assignment.
struct Number {
    int v;
    Number& operator+=(Number rhs) { v += rhs.v; return *this; }
    Number& operator-=(Number rhs) { v -= rhs.v; return *this; }
    Number& operator*=(Number rhs) { v *= rhs.v; return *this; }
};

template<class T, class U> bool same(T x, T y) {
    return std::bit_cast<U>(x) == std::bit_cast<U>(y);
}
template<class T, class U> bool pair_equal(std::complex<T> a, std::complex<T> b) {
    return same<T, U>(a.real(), b.real()) && same<T, U>(a.imag(), b.imag());
}
template<class T, class U> int check() {
    const U sign = U(1) << (sizeof(U) * 8 - 1);
    const U inf = sizeof(T) == 4 ? U(0x7f800000) : U(0x7ff0000000000000ULL);
    const U nan = inf | (sizeof(T) == 4 ? U(0x400000) : U(0x8000000000000ULL));
    using C = std::complex<T>;
    T v[] = {T(0), std::bit_cast<T>(sign), T(1.25), T(-0.5), T(-42),
             std::bit_cast<T>(U(1)), std::bit_cast<T>(U(inf-1)), std::bit_cast<T>(inf),
             std::bit_cast<T>(U(sign|inf)), std::bit_cast<T>(U(nan|17))};
    for (int i = 0; i != 10; ++i) {
        for (int j = 0; j != 10; ++j) {
            C a(v[i], v[9-i]), b(v[j], v[(j+3)%10]);
            C p=a, m=a, t=a;
            p += b;
            m -= b;
            t *= v[j];
            if (!pair_equal<T,U>(a+b, p)) return 1;
            if (!pair_equal<T,U>(a-b, m)) return 2;
            if (!pair_equal<T,U>(a*v[j], t)) return 3;
            if (!pair_equal<T,U>(v[j]*a, t)) return 4;
        }
    }
    return 0;
}
static bool extended(long double x, long double y) {
    using C = std::complex<long double>;
    C a(x, y), b(y, x);
    return a + b == C(x+y, y+x) && a - b == C(x-y, y-x) &&
           a * y == C(x*y, y*y) && x * b == C(y*x, x*x);
}

int main() {
    if (!extended(1.25L, -3.0L) || !extended(0.0L, 0.125L)) return 11;
    std::complex<Number> x(Number{2}, Number{3}), y(Number{7}, Number{4});
    if ((x+y).real().v != 9 || (x-y).imag().v != -1) return 9;
    if ((x*Number{3}).imag().v != 9 || (Number{2}*x).real().v != 4) return 10;
    if (int r = check<float, unsigned>()) return r;
    if (int r = check<double, unsigned long long>()) return r+4;
    return 0;
}
