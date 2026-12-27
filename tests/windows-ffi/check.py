"""Run from a Windows x64 shell with clang-cl and lld-link on PATH."""
from pathlib import Path
import subprocess
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
source = Path(__file__).resolve().parent

with tempfile.TemporaryDirectory() as work:
    def run(*cmd):
        subprocess.run(cmd, check=True, cwd=work, timeout=30)

    run("clang-cl", "/nologo", "/c", "/O2", "/GS-", str(source / "fixture.c"))
    run("lld-link", "/dll", "/noentry", "/nodefaultlib", "fixture.obj", "/out:ftlc_abi.dll")
    for opt in ("-O0", "-O2"):
        run(compiler, "--cache=off", opt, str(source / "records.c"), "-o", "records.exe")
        run(Path(work) / "records.exe")

    def reject(code, expected):
        path = Path(work) / "invalid.c"
        path.write_text(code, encoding="ascii")
        result = subprocess.run([compiler, "--cache=off", path, "-o", "invalid.exe"],
                                cwd=work, capture_output=True, timeout=30)
        if result.returncode == 0 or expected.encode() not in result.stderr:
            raise RuntimeError(f"{code}: expected {expected}, got {result.stderr!r}")

    for fields in ("int x:3;", "int x; unsigned : 4;", "void (*fn)(void);"):
        reject("struct S {" + fields + "};"
               '[[gnu::import_module("x")]] int bad(struct S);'
               "int main(void) { struct S x = {0}; return bad(x); }",
               "plain, unpacked C structs")
    reject("struct S {int a;};"
           '[[gnu::import_module("*")]] struct S dyn(int);'
           "int main(void) { return dyn(1).a; }", "dynamic imports require an address")
