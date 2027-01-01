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

    # The cache must restore an object, even with no main function.
    obj = root / "cached.obj"
    for i in range(2):
        run(coff, "--cache=on", "-O2", "-c", "helper.c", "-o", obj.name)
        if obj.read_bytes() != (root / "support.obj").read_bytes():
            raise RuntimeError("cached output differs")
        obj.unlink()
    print("cached objects OK")
