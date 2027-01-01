"""Verify Win64 CPU intrinsics with clang-cl, lld-link and llvm-objdump on PATH."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
overlay = Path(__file__).resolve().parents[1] / 'include' / 'win64-sdk'

provider = r"""
#include <intrin.h>
#if defined(SYS_kcmp) || defined(__NR_kcmp) || defined(SYS_read) || defined(__NR_openat2)
#error Unexpected Linux syscall number
#endif
int read_twice(int *p) { int x = *p; _ReadBarrier(); return x + *p; }
void store_twice(int *p) { *p = 1; _WriteBarrier(); *p = 2; }
int read_write(int *p) { int x = *p; _ReadWriteBarrier(); return x + *p; }
int read_control(int *p) { return *p + *p; }
void store_control(int *p) { *p = 1; *p = 2; }
void query(int *out, int leaf, int sub) { __cpuidex(out, leaf, sub); }
void basic(int *out, int leaf) { __cpuid(out, leaf); }
void flush(void *p) { _mm_clflush(p); __faststorefence(); }
void flush_opt(void *p) { _mm_clflushopt(p); __builtin_ia32_mfence(); }
"""
gnu = r"""
#include <cpuid.h>
#include <intrin.h>
void query_gnu(int *out, int leaf) {
    int a, b, c, d;
    __cpuid(leaf, a, b, c, d);
    out[0] = a; out[1] = b; out[2] = c; out[3] = d;
}
"""
client = r"""
#include <windows.h>
#include <intrin.h>
#include <stdio.h>
#include <string.h>
int checked_query(int *, int, int);
void basic(int *, int);
void query_gnu(int *, int);
void flush(void *);
void flush_opt(void *);
int main(void) {
    DWORD_PTR mask, system;
    if (!GetProcessAffinityMask(GetCurrentProcess(), &mask, &system)) return 1;
    if (!SetThreadAffinityMask(GetCurrentThread(), mask & (0 - mask))) return 2;
    int ref[4], buf[6] = {17, 0, 0, 0, 0, 29};
    __cpuid(ref, 0);
    int top = ref[0];
    const int leaves[] = {0, 1, 4, 7, 13, (int)0x80000000u};
    int count = 0;
    for (unsigned i = 0; i < sizeof(leaves)/sizeof(*leaves); ++i) {
        int leaf = leaves[i];
        if (leaf > top) continue;
        for (int sub = 0; sub < 4; ++sub) {
            __cpuidex(ref, leaf, sub);
            memset(buf + 1, 0xa5, sizeof(ref));
            if (!checked_query(buf + 1, leaf, sub)) return 3;
            if (memcmp(ref, buf + 1, sizeof(ref))) return 4;
            if (!sub) {
                memset(buf + 1, 0xa5, sizeof(ref));
                basic(buf + 1, leaf);
                if (memcmp(ref, buf + 1, sizeof(ref))) return 5;
                memset(buf + 1, 0xa5, sizeof(ref));
                query_gnu(buf + 1, leaf);
                if (memcmp(ref, buf + 1, sizeof(ref))) return 6;
            }
            if (buf[0] != 17 || buf[5] != 29) return 7;
            ++count;
        }
    }
    __cpuid(ref, 1);
    int standard = !!(ref[3] & (1 << 19));
    if (standard) flush(buf);
    __cpuidex(ref, 7, 0);
    int opt = top >= 7 && (ref[1] & (1 << 23));
    if (opt) flush_opt(buf);
    printf("%d queries, CLFLUSH %s, CLFLUSHOPT %s\n", count,
           standard ? "ran" : "skipped", opt ? "ran" : "skipped");
    return 0;
}
"""
# Check callee-saved registers independently of the caller's register allocation.
guard = r"""
.text
.globl checked_query
checked_query:
    pushq %rbx
    pushq %rdi
    pushq %rsi
    subq $32, %rsp
    movq $17, %rbx
    movq $29, %rdi
    movq $41, %rsi
    callq query
    xorl %eax, %eax
    cmpq $17, %rbx
    jne 1f
    cmpq $29, %rdi
    jne 1f
    cmpq $41, %rsi
    jne 1f
    incl %eax
1:
    addq $32, %rsp
    popq %rsi
    popq %rdi
    popq %rbx
    retq
"""

with tempfile.TemporaryDirectory(prefix="ftlc cpu ") as folder:
    root = Path(folder)
    env = dict(os.environ, TEMP=folder, TMP=folder, TMPDIR=root.as_posix(),
               FTLC_CACHE_DIR=(root / "cache").as_posix())

    def run(*cmd):
        p = subprocess.run(cmd, cwd=root, env=env, capture_output=True, timeout=30)
        if p.returncode:
            raise RuntimeError(f"{cmd}: {p.returncode} {p.stdout!r} {p.stderr!r}")
        return p.stdout.decode()

    for name, text in (("provider.c", provider), ("gnu.c", gnu),
                       ("client.c", client), ("guard.s", guard)):
        (root / name).write_text(text, encoding="ascii")
    run("clang-cl", "/nologo", "/c", "guard.s")
    for opt in ("-O0", "-Os", "-O2", "-O3"):
        for stem in ("provider", "gnu"):
            run(compiler, "-c", opt, "-std=c11", "--cache=off", "-I" + overlay.as_posix(),
                stem + ".c", "-o", stem + ".obj")
        run("clang-cl", "/nologo", "/O2", "/MT", "-fuse-ld=lld",
            "client.c", "guard.obj", "provider.obj", "gnu.obj", "/Feclient.exe")
        print(opt, run(root / "client.exe").strip())
        code = run("llvm-objdump", "-d", "--no-show-raw-insn", "provider.obj")
        for insn in ("cpuid", "clflush", "clflushopt", "mfence"):
            if not re.search(r"\s" + insn + r"\b", code):
                raise RuntimeError(f"{opt}: missing {insn}")
        if opt == "-O3" and len(re.findall(r"\scpuid\b", code)) != 2:
            raise RuntimeError("expected one cpuid per inlined query")
        if opt == "-O3":
            for name, count in (("read_twice", 2), ("store_twice", 2), ("read_write", 2),
                                ("read_control", 1), ("store_control", 1)):
                body = code.split("<" + name + ">:", 1)[1].split("retq", 1)[0]
                if re.search(r"\b(?:[lms]fence|lock|callq?)\b", body):
                    raise RuntimeError(f"{name}: expected only a compiler barrier")
                # Count data memory operands and exclude stack accesses and address arithmetic.
                accesses = [line for line in body.splitlines()
                            if re.search(r"\(%(?!rsp|rbp)r\w+\)", line) and "lea" not in line]
                if len(accesses) != count:
                    raise RuntimeError(f"{name}: expected {count} memory accesses, got {body}")
