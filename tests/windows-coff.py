"""Run with the Win64 object compiler and the ordinary Windows FTLC, in that order.
Requires Windows x64, clang-cl and lld-link on PATH.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

coff, native = (Path(arg).resolve(strict=True) for arg in sys.argv[1:])

# Unrelated compiler on the caller side. The stack argument, widths, structure,
# mixed register classes and indirect call exercise the ABI, beyond a COFF header.
provider = """
typedef struct { long a, b; } Pair;
typedef long (*Callback)(long, long);
extern long bias;
extern long adjust(long);
long probe(long x, long y, long z, long w, long a) {
    return x - y + z * w + a + 10 * sizeof(long);
}
double evaluate(Pair p, double v, Callback cb, int n, double w) {
    return v + w + cb(p.a, p.b) + adjust(n) + bias;
}
"""
client = """
typedef struct { long a, b; } Pair;
__declspec(dllimport) long probe(long, long, long, long, long);
__declspec(dllimport) double evaluate(Pair, double, long (*)(long,long), int, double);
static long diff(long a, long b) { return a - 2 * b; }
int main(void) {
    Pair p = {12, -9};
    if (probe(11, 3, 5, 7, 9) != 92) return 1;
    if (evaluate(p, 0.5, diff, -3, 2.25) != 30.75) return 2;
    return 0;
}
"""

with tempfile.TemporaryDirectory(prefix="ftlc coff ") as folder:
    root = Path(folder)
    env = dict(os.environ, TEMP=folder, TMP=folder, TMPDIR=root.as_posix(),
               FTLC_CACHE_DIR=(root / "cache").as_posix())

    def run(*cmd, reject=None):
        proc = subprocess.run(cmd, cwd=root, env=env, capture_output=True, timeout=30)
        if reject is None:
            ok = proc.returncode == 0
        else:
            ok = proc.returncode == 2 and reject in proc.stderr
        if not ok:
            raise RuntimeError(f"{cmd}: {proc.returncode} {proc.stdout!r} {proc.stderr!r}")

    (root / "provider.c").write_text(provider, encoding="ascii")
    (root / "helper.c").write_text("long bias = 7; long adjust(long n) { return 3 * n; }\n",
                                   encoding="ascii")
    (root / "client.c").write_text(client, encoding="ascii")
    run(native, "--coff", "provider.c", "-o", "wrong.obj", reject=b"FTL_ABI_WIN64")
    run(coff, "--elf-obj", "provider.c", "-o", "wrong.obj", reject=b"x64 Linux")
    run(coff, "provider.c", "-o", "wrong.exe", reject=b"external linker")
    if any(root.glob("wrong.*")):
        raise RuntimeError("an invalid target left output behind")

    def link(*objects):
        run("lld-link", "/dll", "/noentry", "/nodefaultlib", *objects,
            "/export:probe", "/export:evaluate", "/out:sample.dll", "/implib:sample.lib")

    for opt in ("-O0", "-O2"):
        run(coff, "--cache=off", opt, "--coff", "-MMD", "-MF", "provider.d", "provider.c")
        if not (root / "provider.d").read_bytes().startswith(b"provider.obj:"):
            raise RuntimeError("wrong default target in dependency file")
        run(coff, "--cache=off", opt, "-c", "helper.c", "-o", "support.obj")
        for obj in ("provider.obj", "support.obj"):
            if (root / obj).read_bytes()[:2] != b"\x64\x86":
                raise RuntimeError(f"expected an AMD64 COFF object in {obj}")
        link("provider.obj", "support.obj")
        run("clang-cl", "/nologo", "/O2", "/MT", "-fuse-ld=lld", "client.c", "sample.lib",
            "/Feclient.exe")
        run(root / "client.exe")
        run(coff, "--cache=off", opt, "--coff", "provider.c", "helper.c", "-o", "combined.obj")
        link("combined.obj")
        run(root / "client.exe")
        print(opt, "COFF, DLL, Clang caller OK")

    # The UCRT builtin form and the compiler header must agree in both orders.
    crt = "#define offsetof(s,m) __builtin_offsetof(s,m)\n"
    header = "#include <cstddef>\n"
    layout = """
struct Row { char a; int b[3]; };
static_assert(offsetof(Row, b[1]) == 8);
"""
    offset_cmd = [coff, "--cache=off", "-std=c++20", "-Werror", "-c", "offset.cpp", "-o", "offset.obj"]
    for includes in (header, crt + header, header + crt):
        (root / "offset.cpp").write_text(includes + layout, encoding="ascii")
        run(*offset_cmd)
    c_header = "#include <stddef.h>\n"
    c_layout = """
struct Row { char a; int b[3]; };
#define MEMBER b[1]
_Static_assert(offsetof(struct Row, MEMBER) == 8, "wrong offset");
"""
    for includes in (c_header, crt + c_header, c_header + crt):
        (root / "offset.c").write_text(includes + c_layout, encoding="ascii")
        run(coff, "--cache=off", "-std=c11", "-Werror", "-c", "offset.c", "-o", "offset.obj")
    (root / "offset.cpp").write_text(header + "#define offsetof(s,m) 42\n", encoding="ascii")
    bad = subprocess.run(offset_cmd, cwd=root, env=env, capture_output=True, timeout=30)
    if bad.returncode == 0 or b"'offsetof' redefined" not in bad.stderr:
        raise RuntimeError("expected an error for a conflicting offsetof macro")

    # Keep C++ linkage. A C export would not exercise MSVC name mangling.
    (root / "math.cpp").write_text(
        "namespace example { long mix(long x, long y) { return x * 3 - y; } }\n",
        encoding="ascii")
    (root / "caller.cpp").write_text(
        "namespace example { long mix(long, long); }\n"
        "int main() { return example::mix(-13, 3) == -42 ? 0 : 1; }\n",
        encoding="ascii")
    run(coff, "--cache=off", "-std=c++17", "-O2", "-c", "math.cpp")
    run("clang-cl", "/nologo", "/O2", "/MT", "-fuse-ld=lld", "caller.cpp", "math.obj",
        "/Fecaller.exe")
    run(root / "caller.exe")
    print("C++ caller OK")

    # The Win64 CRT takes size_t. A second overload taking unsigned long
    # makes even calls with an integer literal ambiguous in the runtime.
    (root / "counts.cpp").write_text(r"""
using Count = unsigned long long;
extern "C" {
void *memcpy(void *, const void *, Count);
void *memset(void *, int, Count);
void *memmove(void *, const void *, Count);
int memcmp(const void *, const void *, Count);
void *memchr(const void *, int, Count);
int strncmp(const char *, const char *, Count);
int check(const char *src, char *out, Count n) {
    if (memset(out, '#', 1026) != out) return 1;
    if (memcpy(out, src, n) != out) return 2;
    if (memcmp(out, src, n) || strncmp(out, src, n)) return 3;
    if (memmove(out + 1, out, n) != out + 1) return 4;
    if (memchr(out, '#', 1026) != (n ? out + n + 1 : out)) return 5;
    return memcmp(out + 1, src, n) ? 6 : 0;
}
}
""", encoding="ascii")
    (root / "counts-client.c").write_text(r"""
#include <string.h>
int check(const char *, char *, size_t);
int main(void) {
    char src[1024], out[1026];
    for (int i = 0; i < 1024; ++i) src[i] = 'a' + i % 23;
    for (int n = 0; n <= 1024; ++n) {
        int rc = check(src, out, n);
        if (rc) return rc;
        if (memcmp(out + 1, src, n) || out[n+1] != '#') return 7;
    }
    return 0;
}
""", encoding="ascii")
    for opt in ("-O0", "-O3"):
        run(coff, "--cache=off", "-std=c++17", opt, "-c", "counts.cpp")
        run("clang-cl", "/nologo", "/O2", "/MT", "-fuse-ld=lld",
            "counts-client.c", "counts.obj", "/Fecounts.exe")
        run(root / "counts.exe")
        print(opt, "C++ CRT sizes OK")

    # Neither defining object uses the constant. A third object must be
    # able to find it, and two identical definitions must link together.
    (root / "constant.cpp").write_text(r"""
struct Record { unsigned word[4]; };
extern "C" const Record shared;
extern "C" const Record __declspec(selectany) shared = {{11, 22, 33, 44}};
""", encoding="ascii")
    (root / "read.c").write_text(r"""
struct Record { unsigned word[4]; };
extern const struct Record shared;
int main(void) {
    for (unsigned i = 0; i < 4; ++i)
        if (shared.word[i] != (i + 1) * 11) return 1;
    return 0;
}
""", encoding="ascii")
    run(coff, "--cache=off", "-std=c++17", "-O3", "-c", "constant.cpp")
    (root / "second.obj").write_bytes((root / "constant.obj").read_bytes())
    run("clang-cl", "/nologo", "/O2", "/MT", "-fuse-ld=lld",
        "read.c", "constant.obj", "second.obj", "/Feread.exe")
    run(root / "read.exe")
    print("C++ selectany definitions OK")

    (root / "caller.c").write_text(r"""
typedef unsigned long long Size;
int storage(Size, int);
int inspect(unsigned char *p, unsigned char *q, unsigned char *r, Size n, int level) {
    if (p[0] != 17 || p[n - 1] != 38 || q[n] != 71 || r[0] != 42) return 1;
    p[0] = 3;
    return level ? storage(n + 3, level - 1) : 0;
}
int main(void) {
    if (storage(0, 0)) return 1;
    for (int i = 0; i < 128; ++i)
        if (storage(65536 + i, 2)) return 2;
    return 0;
}
""", encoding="ascii")
    storage = Path(__file__).with_name("windows-alloca.c").read_bytes()
    for lang in ("c", "cpp"):
        source = "storage." + lang
        (root / source).write_bytes(storage)
        for opt in ("-O0", "-O3"):
            run(coff, "--cache=off", opt, "-c", source, "-o", "storage.obj")
            run("clang-cl", "/nologo", "/O2", "/MT", "-fuse-ld=lld",
                "caller.c", "storage.obj", "/Festorage.exe")
            run(root / "storage.exe")
    (root / "other.c").write_text("int _alloca(int); int test(int i) { return _alloca(i); }")
    (root / "definition.c").write_text(r"""
int test(int);
int _alloca(int n) { return n + 2; }
int main(void) { return test(40) != 42; }
""", encoding="ascii")
    run(coff, "--cache=off", "-c", "other.c", "-o", "other.obj")
    run(coff, "--cache=off", "-c", "definition.c", "-o", "definition.obj")
    run("clang-cl", "/nologo", "-fuse-ld=lld", "other.obj", "definition.obj",
        "/Feother.exe", "/link", "/defaultlib:libcmt", "/defaultlib:oldnames")
    run(root / "other.exe")
    print("C and C++ temporary storage OK")

    # The cache must restore an object, even with no main function.
    obj = root / "cached.obj"
    for i in range(2):
        run(coff, "--cache=on", "-O2", "-c", "helper.c", "-o", obj.name)
        if obj.read_bytes() != (root / "support.obj").read_bytes():
            raise RuntimeError("cached output differs")
        obj.unlink()
    print("cached objects OK")
