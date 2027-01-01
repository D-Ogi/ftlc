"""Win64 COFF interoperability with the Windows SDK, clang-cl and lld-link."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("compiler", type=Path)
parser.add_argument("-I", dest="includes", type=Path, action="append", required=True,
                    help="MSVC, UCRT, shared and UM include directories, in search order")
args = parser.parse_args()
compiler = args.compiler.resolve(strict=True)
overlay = Path(__file__).resolve().parents[1] / "include" / "win64-sdk"
includes = ["-I" + p.resolve(strict=True).as_posix() for p in (overlay, *args.includes)]

provider = r"""
#if defined(_MSVC_LANG) || defined(__cplusplus)
#error C mode must not enable C++ header paths
#endif
#include <stdarg.h>
#include <stdio.h>
#include <corecrt_wstring.h>
#include <intrin.h>
#include <math.h>
__declspec(thread) int local_value;
__declspec(selectany) int shared_value = 31;
__declspec(selectany) int other_value = 42;
int *shared_address(void) { return &shared_value; }
_Static_assert(sizeof(1i64) == 8 && sizeof(1UI64) == 8, "width");
_Static_assert(0xffffffffffffffffui64 > 0 && -1i64 < 0, "sign");
long long maximum(void) { return 9223372036854775807I64; }
wchar_t *token(wchar_t *s, const wchar_t *d, wchar_t **p) { return wcstok(s, d, p); }
double pairs(int n, ...) {
    va_list ap;
    va_start(ap, n);
    double sum = 0;
    for (int j = 0; j < n; ++j) {
        int i = va_arg(ap, int);
        double v = va_arg(ap, double);
        sum += v * i;
    }
    va_end(ap);
    return sum;
}
int format(char *dst, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(dst, 160, fmt, ap);
    va_end(ap);
    return n;
}
int scan(unsigned long long x) {
    unsigned long hi, lo;
    if (!_BitScanReverse64(&hi, x)) return -1;
    if (!_BitScanForward64(&lo, x)) return -2;
    return hi * 256 + lo + __popcnt64(x) * 65536;
}
int nan_once(float x) {
    int i = 0;
    float values[2] = {x, 0};
    int result = isnan(values[i++]);
    return i == 1 ? !!result : -1;
}
"""
client = r"""
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <math.h>
__declspec(selectany) int shared_value = 31;
extern int other_value;
int *shared_address(void);
long long maximum(void);
wchar_t *token(wchar_t *, const wchar_t *, wchar_t **);
double pairs(int, ...);
int format(char *, const char *, ...);
int scan(unsigned long long);
int nan_once(float);
int main(void) {
    if (shared_address() != &shared_value || shared_value != 31 || other_value != 42) return 1;
    if (maximum() != INT64_MAX) return 2;
    wchar_t a[] = L"\u0105,\u0411\u0412,\u4e00", b[] = L"x:y", *p = NULL, *q = NULL;
    if (token(a, L",", &p) != a || wcscmp(a, L"\u0105") != 0) return 3;
    if (token(b, L":", &q) != b || token(NULL, L",", &p) != a + 2) return 4;
    if (wcscmp(a + 2, L"\u0411\u0412") || token(NULL, L":", &q) != b + 2) return 5;
    if (token(NULL, L",", &p) != a + 5 || token(NULL, L",", &p)) return 6;
    if (pairs(0) || pairs(4, 4, 0.5, -1, 2.0, 30, 1.25, 99, -0.5) != -12.0) return 7;
    char buffer[160];
    int n = format(buffer, "%d/%s/%.2f/%lld", -87, "xyz", 2.5, 0x100000005LL);
    if (n != 23 || strcmp(buffer, "-87/xyz/2.50/4294967301")) return 8;
    if (nan_once(0.0f) || nan_once(INFINITY) || nan_once(NAN) != 1) return 9;
    uint64_t x = 32985;
    for (int i = 0; i < 65536; i++) {
        uint64_t v = i == 0 ? 0 : i < 65 ? (1ULL << (i - 1)) : x;
        int ref = v ? ((63 - __builtin_clzll(v)) * 256 + __builtin_ctzll(v)
                       + __builtin_popcountll(v) * 65536) : -1;
        if (scan(v) != ref) return 10;
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
    }
    return 0;
}
"""
bad_return = """
typedef unsigned short wc;
wc *wcstok(wc *, const wc *, wc **);
int *bad(wc *s, const wc *d, wc **p) { return wcstok(s, d, p); }
"""
cpp = """
#if !defined(_MSVC_LANG) || _MSVC_LANG != __cplusplus || _MSVC_LANG != EXPECTED
#error Wrong language mode
#endif
int mode() { return _MSVC_LANG; }
"""

with tempfile.TemporaryDirectory(prefix="ftlc sdk ") as folder:
    root = Path(folder)
    env = dict(os.environ, TEMP=folder, TMP=folder, TMPDIR=root.as_posix(),
               FTLC_CACHE_DIR=(root / "cache").as_posix())

    def run(*cmd, reject=None):
        proc = subprocess.run(cmd, cwd=root, env=env, capture_output=True, timeout=30)
        if reject is None:
            ok = proc.returncode == 0
        else:
            ok = proc.returncode == 1 and reject in proc.stderr
        if not ok:
            raise RuntimeError(f"{cmd}: {proc.returncode} {proc.stdout!r} {proc.stderr!r}")

    for name, text in (("provider.c", provider), ("client.c", client),
                       ("bad.c", bad_return), ("mode.cpp", cpp)):
        (root / name).write_text(text, encoding="ascii")
    for mode, value in (("c++17", "201703L"), ("c++20", "202002L")):
        run(compiler, "-c", "-std=" + mode, "-DEXPECTED=" + value, "mode.cpp", "-o", "mode.obj")
    for opt in ("-O0", "-O3"):
        flags = [compiler, "--cache=off", opt, "-std=c11", "-march=x86-64-v3", "-c", *includes]
        run(*flags, "bad.c", "-o", "bad.obj", reject=b"incompatible pointer types")
        run(*flags, "provider.c", "-o", "provider.obj")
        run("clang-cl", "/nologo", "/O2", "/MT", "-fuse-ld=lld",
            "client.c", "provider.obj", "/Feclient.exe")
        run(root / "client.exe")
        print(opt, "Windows C headers and Clang caller OK")
