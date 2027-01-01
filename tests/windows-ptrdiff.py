"""Check the Win64 pointer subtraction type as well as its width and value."""
from pathlib import Path
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
cpp = r"""
template<class T> T pick(T a, T b) { return a < b ? a : b; }
static_assert(sizeof(long)==4 && sizeof(long long)==8);
struct Record { int x[3]; };
template<class T> int check() {
    T values[8]{};
    const T *left=values, *right=values+7;
    static_assert(__is_same(decltype(right-left), __PTRDIFF_TYPE__));
    auto x = pick(right-left, static_cast<__PTRDIFF_TYPE__>(5));
    return x != 5 || left-right != -7 || left-left != 0;
}
int main() { return check<char>() || check<Record>() || check<long long>(); }
"""
c = r"""
#define VALUE_TYPE(p) _Generic((p)-(p), long long: 1, default: 0)
_Static_assert(VALUE_TYPE((char *)0), "char difference");
_Static_assert(VALUE_TYPE((double *)0), "double difference");
static long long diff(int n, int (*p)[n], int (*q)[n]) {
    _Static_assert(VALUE_TYPE(p), "variable-length element difference");
    return p-q;
}
int main(void) {
    int a[5][3];
    return diff(3, a+4, a) != 4 || diff(3, a, a+3) != -3;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    def run(*cmd):
        sp.run(cmd, check=True, cwd=tmp, timeout=30)
    for ext, text, std in [("cpp",cpp,"c++17"),("c",c,"c11")]:
        src = "diff." + ext
        Path(tmp, src).write_text(text)
        for opt in ("-O0", "-O3"):
            run(compiler, opt, "--cache=off", "-std=" + std, "-c", src, "-o", "diff.obj")
            run("clang-cl", "/nologo", "-fuse-ld=lld", "diff.obj", "/Fediff.exe",
                "/link", "/defaultlib:libcmt.lib", "/defaultlib:oldnames.lib")
            run(Path(tmp, "diff.exe"))
            print(std, opt, "Win64 pointer difference passed")
