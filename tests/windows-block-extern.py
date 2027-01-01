"""Compare block extern names to Clang in the Microsoft x64 ABI."""
from pathlib import Path
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
cases = [
    'extern "C" {int f(){extern int value;return value;}}',
    'extern "C" int f(){extern int value;return value;}',
    'int f(){extern int value;return value;}',
    'extern "C" int value; int f(){extern int value;return value;}',
    'extern "C" {static inline int f(){extern int value;return value;}} int g(){return f();}',
    'namespace a {int f(){extern int value;return value;}}',
    'extern "C" {struct S{int f(){extern int value;return value;}};} int g(S *s){return s->f();}',
    'extern "C" int f(); int f(){extern int value;return value;}',
    'extern "C" {extern "C++" int f(){extern int value;return value;}}',
    'extern "C" {struct S{int f();};} int S::f(){extern int value;return value;}',
    'extern "C" {int f(){return [](){extern int value;return value;}();}}',
    'extern "C" {struct A {int a;struct B {int b;struct C {int c;friend int probe(C){extern int value;return value;}};};};}'
    'int get(A::B::C c){return probe(c);}',
]

with tempfile.TemporaryDirectory() as tmp:
    def referenced(cmd, path):
        sp.run(cmd, cwd=tmp, check=True, timeout=30)
        symbols = sp.check_output(["llvm-nm", "--undefined-only", path], cwd=tmp, text=True)
        return [s.split()[-1] for s in symbols.splitlines() if "value" in s]

    for index, code in enumerate(cases):
        Path(tmp, "input.cpp").write_text(code + "\n")
        expected = referenced(["clang-cl", "/nologo", "/std:c++17", "/c", "input.cpp", "/Foexpected.obj"], "expected.obj")
        actual = referenced([compiler, "--cache=off", "-std=c++17", "-nostdinc++", "-c", "input.cpp",
                             "-o", "actual.obj"], "actual.obj")
        if len(expected) != 1 or actual != expected:
            raise RuntimeError(f"Case {index}, expected {expected}, got {actual}")
print(len(cases), "block extern name checks passed")
