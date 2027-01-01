"""Check the out-of-line x64 SDK subset with an independent C caller."""
from pathlib import Path
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
source = Path(__file__).resolve().parents[1] / "src/os/windows/sdk_compat.c"
client = r"""
#include <windows.h>
#include <intrin.h>
#include <math.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>

long exchange32(volatile long*,long) __asm__("_InterlockedExchange");
long compare32(volatile long*,long,long) __asm__("_InterlockedCompareExchange");
long long compare64(volatile long long*,long long,long long) __asm__("_InterlockedCompareExchange64");
void *compare_ptr(void *volatile *,void *,void *) __asm__("_InterlockedCompareExchangePointer");
long or32(volatile long*,long) __asm__("_InterlockedOr");
long and32(volatile long*,long) __asm__("_InterlockedAnd");
long long and64(volatile long long*,long long) __asm__("_InterlockedAnd64");
long long or64(volatile long long*,long long) __asm__("_InterlockedOr64");
long add32(volatile long*,long) __asm__("_InterlockedExchangeAdd");
long dec32(volatile long*) __asm__("_InterlockedDecrement");
long inc32(volatile long*) __asm__("_InterlockedIncrement");
unsigned long long read64(unsigned long) __asm__("__readgsqword");
float round32(float) __asm__("__roundf");

enum { workers = 8, rounds = 25000 };
static volatile long count, mask;
static volatile long remaining = workers*rounds, sum, clear32 = -1;
static volatile long long total, clear64 = -1, set64;
static void *volatile winner;
static int tokens[workers];
static volatile long wins;
static DWORD WINAPI run_worker(void *arg) {
    long bit = 1L << (uintptr_t)arg;
    if (or32(&mask, bit) & bit) return 1;
    long long high = (long long)bit << 40;
    if (!(and32(&clear32, ~bit) & bit)) return 5;
    if (!(and64(&clear64, ~high) & high)) return 6;
    if (or64(&set64, high) & high) return 7;
    void *token = &tokens[(uintptr_t)arg];
    void *prior = compare_ptr(&winner, token, NULL);
    if (!prior) inc32(&wins);
    if (compare_ptr(&winner, NULL, NULL) != (prior ? prior : token)) return 4;
    if ((void*)(uintptr_t)read64(offsetof(NT_TIB, Self)) != NtCurrentTeb()) return 2;
    for (int i = 0; i < rounds; ++i) {
        long left = dec32(&remaining);
        if (left < 0 || left >= rounds*workers) return 8;
        long before = add32(&sum, 3);
        if (before < 0 || before >= 3*rounds*workers || before % 3) return 9;
        long k = inc32(&count);
        if (k < 1 || k > rounds*workers) return 3;
        long long old = compare64(&total, 0, 0);
        for (;;) {
            long long got = compare64(&total, old + 1, old);
            if (got == old) break;
            old = got;
        }
    }
    return 0;
}
int main(void) {
    volatile long x = 5;
    volatile long long y = 0x1234567887654321LL;
    if (exchange32(&x, -2) != 5 || x != -2) return 1;
    if (compare32(&x, 7, 3) != -2 || x != -2) return 2;
    if (compare32(&x, 7, -2) != -2 || x != 7) return 3;
    if (or32(&x, 0x60) != 7 || x != 0x67) return 4;
    x = LONG_MAX;
    if (inc32(&x) != LONG_MIN || x != LONG_MIN) return 5;
    if (compare64(&y, 3, 0x87654321LL) != 0x1234567887654321LL || y != 0x1234567887654321LL) return 6;
    if (compare64(&y, -1, 0x1234567887654321LL) != 0x1234567887654321LL || y != -1) return 7;
    if (dec32(&x) != LONG_MAX || x != LONG_MAX) return 17;
    if (add32(&x, 2) != LONG_MAX || x != LONG_MIN + 1) return 18;
    if (add32(&x, -2) != LONG_MIN + 1 || x != LONG_MAX) return 19;
    if (and32(&x, 0x101) != LONG_MAX || x != 0x101) return 20;
    if (and64(&y, LLONG_MIN | 5) != -1 || y != (LLONG_MIN | 5)) return 21;
    if (or64(&y, 1LL << 33) != (LLONG_MIN | 5) || y != (LLONG_MIN | (1LL << 33) | 5)) return 22;
    void *volatile ptr = (void *)&x;
    void *wrong = (void *)((uintptr_t)&x ^ ((uintptr_t)1 << 32));
    if (compare_ptr(&ptr, NULL, wrong) != (void *)&x || ptr != (void *)&x) return 13;
    if (compare_ptr(&ptr, (void *)&y, (void *)&x) != (void *)&x || ptr != (void *)&y) return 14;
    if (compare_ptr(&ptr, NULL, (void *)&y) != (void *)&y || ptr) return 15;
    const float values[] = {-2.5f,-1.5f,-0.5f,-0.4f,-0.0f,0.0f,0.4f,0.5f,1.5f,2.5f,8388609.f,INFINITY,-INFINITY,NAN};
    for (unsigned i = 0; i < sizeof(values) / sizeof(*values); ++i) {
        float a = round32(values[i]), b = roundf(values[i]);
        if (memcmp(&a, &b, sizeof(a)) && !(isnan(a) && isnan(b))) return 8;
    }
    HANDLE h[workers];
    for (int i = 0; i < workers; ++i) {
        h[i] = CreateThread(NULL, 0, run_worker, (void*)(uintptr_t)i, 0, NULL);
        if (!h[i]) return 9;
    }
    if (WaitForMultipleObjects(workers, h, TRUE, 15000) != WAIT_OBJECT_0) return 10;
    for (int i = 0; i < workers; ++i) {
        DWORD code;
        if (!GetExitCodeThread(h[i], &code) || code) return 11;
        CloseHandle(h[i]);
    }
    if (wins != 1 || !winner) return 16;
    long all = (1L << workers) - 1;
    if (remaining || sum != 3*workers*rounds || clear32 != ~all) return 23;
    if (clear64 != ~((long long)all << 40) || set64 != ((long long)all << 40)) return 24;
    printf("count %ld total %lld mask %ld\n", count, total, mask);
    return count == workers*rounds && total == count && mask == (1L<<workers)-1 ? 0 : 12;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    def run(*cmd):
        sp.run(cmd, check=True, cwd=tmp, timeout=30)
    Path(tmp, "client.c").write_text(client)
    run("clang-cl", "/nologo", "/O2", "/MT", "/c", "client.c")
    syms = sp.check_output(["llvm-nm", "--undefined-only", "client.obj"], cwd=tmp, text=True)
    names = {line.split()[-1] for line in syms.splitlines() if line.strip()}
    for sym in ("_InterlockedExchange", "_InterlockedCompareExchange", "_InterlockedCompareExchange64",
                "_InterlockedDecrement", "_InterlockedExchangeAdd", "_InterlockedAnd", "_InterlockedAnd64", "_InterlockedOr64",
                "_InterlockedCompareExchangePointer", "_InterlockedOr", "_InterlockedIncrement", "__readgsqword", "__roundf"):
        if sym not in names:
            raise RuntimeError(f"Caller did not reference {sym}")
    for opt in ("-O0", "-O3"):
        run(compiler, opt, "--cache=off", "-D_WIN64", "-D_M_X64=100", "-c", source, "-o", "runtime.obj")
        run("clang-cl", "/nologo", "-fuse-ld=lld", "client.obj", "runtime.obj", "/Fecheck.exe")
        run(Path(tmp, "check.exe"))
        print(opt, "Win64 runtime checks passed")
