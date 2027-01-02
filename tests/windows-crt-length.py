"""Check Win64 CRT declarations, short copies, overlap and byte fills."""
from pathlib import Path
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
# Match the SDK even when no built-in header was included before the prototype.
decl = """
#ifdef __cplusplus
extern "C" {
#endif
typedef unsigned long long Count;
void *memcpy(void *, const void *, Count);
void *memmove(void *, const void *, Count);
void *memset(void *, int, Count);
"""
end = """
#ifdef __cplusplus
}
#endif
"""
cases = (
    ("memcpy", "s", (0, 3, 16, 24, 63, 128)),
    ("memmove", "s", (0, 1, 7, 16, 27, 32)),
    ("memset", "0x1ab", (0, 5, 16, 40, 64)),
)
caller = """
static unsigned char data[320], orig[320];
static unsigned long long length;
static int check(void *(*f)(void *, const void *), int n, int dst, int src) {
    for (int i = 0; i < 320; i++) data[i] = orig[i] = (unsigned char)(13 * i + n);
    length = n;
    if (f(data + dst, data + src) != data + dst) return 1;
    for (int i = 0; i < 320; i++) {
        int expected = orig[i];
        if (i >= dst && i < dst + n)
            expected = src ? orig[src + i - dst] : 0xab;
        if (data[i] != expected) return 1;
    }
    return 0;
}
"""
fixed, dynamic, prototypes, calls = [], [], [], []
for func, arg, sizes in cases:
    dynamic.append(f"void *v{func}(void *d, const void *s, Count n) {{ return {func}(d, {arg}, n); }}")
    prototypes.append(f"void *v{func}(void *, const void *, unsigned long long);")
    prototypes.append(f"static void *call_{func}(void *d, const void *s) {{ return v{func}(d, s, length); }}")
    for n in sizes:
        name = f"test_{func}_{n}"
        sig = f"void *{name}(void *d, const void *s)"
        fixed.append(f"{sig} {{ return {func}(d, {arg}, {n}); }}")
        prototypes.append(sig + ";")
        offsets = {"memcpy": [(9, 161)], "memmove": [(9, 12), (12, 9), (9, 9)], "memset": [(9, 0)]}
        for dst, src in offsets[func]:
            for f in (name, f"call_{func}"):
                calls.append(f"if (check({f}, {n}, {dst}, {src})) return {len(calls) + 1};")

with tempfile.TemporaryDirectory(prefix="ftlc memory ") as tmp:
    def run(*cmd):
        return sp.check_output(cmd, cwd=tmp, text=True, timeout=60)

    Path(tmp, "caller.c").write_text(caller + "\n".join(prototypes) +
                                     "\nint main(void) {\n" + "\n".join(calls) + "\nreturn 0;\n}")
    run("clang-cl", "/nologo", "/O2", "/MT", "/c", "caller.c")
    for lang in ("c", "cpp"):
        src = "subject." + lang
        for functions, expect_calls in ((dynamic, True), (fixed, False)):
            obj = "dynamic.obj" if expect_calls else "fixed.obj"
            Path(tmp, src).write_text(decl + "\n".join(functions) + end)
            run(compiler, "-O3", "--cache=off", "-c", src, "-o", obj)
            symbols = run("llvm-nm", "--undefined-only", obj).split()
            for func, _, _ in cases:
                if (func in symbols) != expect_calls:
                    raise RuntimeError(f"{lang}: unexpected call selection for {func}: {symbols}")
        run("clang-cl", "/nologo", "-fuse-ld=lld", "fixed.obj", "dynamic.obj", "caller.obj", "/Fecheck.exe")
        run(Path(tmp, "check.exe"))
