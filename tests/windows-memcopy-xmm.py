"""Check that optimized Win64 string copies preserve XMM15 for a Clang caller."""
from pathlib import Path
import os
import shutil
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
clang = Path(sys.argv[2]).resolve(strict=True) if len(sys.argv) > 2 else shutil.which("clang-cl")
assert clang, "clang-cl is required for the independent Win64 caller"

target = r"""
#include <string.h>
void observe(const char *);
void copy_strings(void) {
    char passes[1024];
    strcpy(passes, "default<O0>");
    observe(passes);
    strcpy(passes, "sroa,early-cse,simplifycfg,reassociate,mem2reg,instsimplify,instcombine<no-verify-fixpoint>");
    observe(passes);
    observe(passes);
    observe(passes);
    observe(passes);
    observe(passes);
    observe(passes);
    observe(passes);
    observe(passes);
}
"""
client = r"""
#include <string.h>
typedef struct { unsigned char v[16]; } Block;
static const Block marker = {{1, 21, 3, 43, 5, 65, 7, 87,
                              9, 109, 11, 12, 13, 14, 15, 16}};
static volatile int observed;
void observe(const char *text) { observed += (unsigned char)text[0]; }
void copy_strings(void);
int main(void) {
    Block after;
    __asm__ volatile("movdqu %0, %%xmm15" : : "m"(marker) : "xmm15");
    copy_strings();
    __asm__ volatile("movdqu %%xmm15, %0" : "=m"(after) : : "memory");
    if (observed != 'd' + 8 * 's') return 1;
    if (memcmp(&marker, &after, 16)) return 2;
    return 0;
}
"""
with tempfile.TemporaryDirectory(dir=Path(__file__).resolve().parents[2]) as d:
    root = Path(d)
    (root / "target.c").write_text(target)
    (root / "client.c").write_text(client)
    def run(*cmd):
        return sp.run(cmd, check=True, cwd=root, timeout=40)
    run(compiler, "-O3", "--cache=off", "-std=c11", "-c", "target.c", "-o", "target.obj")
    run(clang, "/nologo", "/O2", "/MT", "/c", "client.c", "/Foclient.obj")
    run(clang, "/nologo", "-fuse-ld=lld", "client.obj", "target.obj", "/Fexmm15.exe",
        "/link", "/defaultlib:libcmt.lib", "/defaultlib:oldnames.lib")
    result = sp.run([root / "xmm15.exe"], cwd=root, timeout=20)
    print("Win64 XMM15 preservation:", "PASS" if result.returncode == 0 else f"FAIL {result.returncode}")
    sys.exit(result.returncode)
