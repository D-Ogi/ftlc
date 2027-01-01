"""The feature-test macro changes how iterator libraries implement inequality."""
from pathlib import Path
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
source = r"""
#if __cplusplus < 202002L
#if defined(__cpp_impl_three_way_comparison) || defined(__cpp_lib_three_way_comparison)
#error Three-way comparison advertised before C++20
#endif
#elif __cpp_impl_three_way_comparison < 201907L
#error Missing three-way comparison
#elif defined(TEST_BUILTIN_STL) && __cpp_lib_three_way_comparison < 201907L
#error Missing C++20 library comparison support
#elif !defined(TEST_BUILTIN_STL) && defined(__cpp_lib_three_way_comparison)
#error Library support advertised without the standard include path
#endif
template<class Derived> struct Facade {
#ifndef __cpp_impl_three_way_comparison
    bool operator!=(const Derived& other) const {
        return !(static_cast<const Derived&>(*this) == other);
    }
#endif
};
struct Cursor : Facade<Cursor> {
    int pos;
    friend bool operator==(const Cursor& a, const Cursor& b) { return a.pos == b.pos; }
};
bool different(const Cursor& a, const Cursor& b) { return a != b; }
"""
with tempfile.TemporaryDirectory() as temp:
    Path(temp, "cursor.cpp").write_text(source)
    for std in ["c++17", "c++20", "c++23"]:
        for option in ["-DTEST_BUILTIN_STL=1", "-nostdinc++"]:
            sp.run([compiler, "--cache=off", "-std=" + std, option, "-c", "cursor.cpp", "-o", "cursor.o"],
                   cwd=temp, check=True, timeout=30)
            print(std, option, "iterator inequality passed")
