"""Local class symbols must be distinct and reproducible across compiler processes."""
from pathlib import Path
import re
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
source = """
extern "C" int first(int n) {
    struct Guard {
        int* p;
        __declspec(noinline) ~Guard() { *p += 3; }
    };
    { Guard g{&n}; }
    return n;
}
extern "C" int second(int n) {
    struct Guard {
        int* p;
        __declspec(noinline) ~Guard() { *p *= 5; }
    };
    { Guard g{&n}; }
    return n;
}
"""
other = """
extern "C" int third(int n) {
    struct Guard {
        int* p;
        __declspec(noinline) ~Guard() { *p -= 4; }
    };
    { Guard g{&n}; }
    return n;
}
"""
client = """
extern "C" int first(int);
extern "C" int second(int);
extern "C" int third(int);
int main() { return first(6) == 9 && second(6) == 30 && third(6) == 2 ? 0 : 1; }
"""

with tempfile.TemporaryDirectory() as out:
    obj = Path(out, "guards.obj")
    Path(out, "guards.cpp").write_text(source)
    Path(out, "client.cpp").write_text(client)
    Path(out, "other.cpp").write_text(other)
    for opt in ("-O0", "-O3"):
        samples = []
        for _ in range(3):
            sp.run([compiler, "--cache=off", "-nostdinc++", "-std=c++20", opt, "-c", "guards.cpp", "-o", obj],
                   cwd=out, check=True, timeout=60)
            samples.append(obj.read_bytes())
        if len(set(samples)) != 1:
            raise RuntimeError(f"{opt}: repeated COFF objects differ")
        names = sp.check_output(["llvm-nm", obj], cwd=out, timeout=60)
        ids = re.findall(rb"\?\?1Guard@\?L_(\d+)@", names)
        if sorted(ids) != [b"1", b"2"]:
            raise RuntimeError(f"{opt}: expected distinct local destructors, got {ids!r}")
        sp.run([compiler, "--cache=off", "-nostdinc++", "-std=c++20", opt, "-c", "other.cpp", "-o", "other.obj"],
               cwd=out, check=True, timeout=60)
        sp.run(["clang-cl", "/nologo", "-fuse-ld=lld", "client.cpp", obj, "other.obj", "/Fecheck.exe"],
               cwd=out, check=True, timeout=60)
        sp.run([Path(out, "check.exe")], cwd=out, check=True, timeout=60)
        print(opt, "distinct and reproducible local class names")
