"""Check Win64 by-value calls for a small record with user-written assignment."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
clang = Path(sys.argv[2]).resolve(strict=True)
common = r"""
struct Eight {
    unsigned long long word;
    Eight& operator=(const Eight& other) { word = other.word; return *this; }
};
static_assert(sizeof(Eight) == 8);
extern "C" unsigned long long mix(Eight a, int n, Eight b);
extern "C" Eight bounce(Eight a);
struct EightCopy {
    unsigned long long word;
    explicit EightCopy(unsigned long long value) : word(value) {}
    EightCopy(const EightCopy& other) : word(other.word) {}
};
static_assert(sizeof(EightCopy) == 8);
extern "C" unsigned long long mix_copy(EightCopy a, int n, EightCopy b);
extern "C" EightCopy bounce_copy(EightCopy a);
"""
callee = r"""
extern "C" unsigned long long mix(Eight a, int n, Eight b) {
    return (a.word ^ (b.word << 1)) + (unsigned)n;
}
extern "C" Eight bounce(Eight a) { return a; }
extern "C" unsigned long long mix_copy(EightCopy a, int n, EightCopy b) {
    return (a.word ^ (b.word << 1)) + (unsigned)n;
}
extern "C" EightCopy bounce_copy(EightCopy a) { return a; }
"""
caller = r"""
int main() {
    for (unsigned n = 0; n < 2048; ++n) {
        Eight a{0x9e3779b97f4a7c15ULL * n}, b{~a.word};
        if (mix(a, (int)n, b) != (a.word ^ (b.word << 1)) + n) return 1;
        if (bounce(a).word != a.word) return 2;
        EightCopy c{a.word}, d{b.word};
        if (mix_copy(c, (int)n, d) != (c.word ^ (d.word << 1)) + n) return 3;
        if (bounce_copy(c).word != c.word) return 4;
    }
    return 0;
}
"""
with tempfile.TemporaryDirectory() as work:
    root = Path(work)
    env = dict(os.environ, TEMP=work, TMP=work, TMPDIR=work)
    (root / "callee.cpp").write_text(common + callee)
    (root / "caller.cpp").write_text(common + caller)
    for opt in ("-O0", "-O3"):
        for ftl_part, clang_part in (("callee", "caller"), ("caller", "callee")):
            subprocess.run([compiler, opt, "--cache=off", "-std=c++17", "-c", ftl_part + ".cpp",
                            "-o", "ftlc.obj"], cwd=root, env=env, check=True, timeout=30)
            subprocess.run([clang, "/nologo", "/O2", "/MT", "/std:c++17", "-Wno-return-type-c-linkage", "/c", clang_part + ".cpp",
                            "/Foclang.obj"], cwd=root, env=env, check=True, timeout=30)
            subprocess.run([clang, "/nologo", "-fuse-ld=lld", "ftlc.obj", "clang.obj", "/Fecheck.exe",
                            "/link", "/defaultlib:libcmt.lib", "/defaultlib:oldnames.lib"],
                           cwd=root, env=env, check=True, timeout=30)
            subprocess.run([root / "check.exe"], cwd=root, env=env, check=True, timeout=30)
            print(opt, ftl_part, "Win64 by-value ABI passed")
