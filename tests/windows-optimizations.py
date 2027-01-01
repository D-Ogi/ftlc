"""Run the Windows C and C++ optimizer tests with the two native FTLC builds."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("coff", type=Path, help="Win64 COFF compiler")
parser.add_argument("native", type=Path, help="whole-program Windows compiler")
args = parser.parse_args()
tests = Path(__file__).resolve().parent
tables = tests / "constexpr-temporary-array.cpp"
narrow = tests / "narrow-select.c"
strings = tests / "string-move-append.cpp"

with tempfile.TemporaryDirectory(prefix="ftlc opt ") as folder:
    root = Path(folder)
    env = dict(os.environ, TEMP=folder, TMP=folder, TMPDIR=root.as_posix(),
               FTLC_CACHE_DIR=(root / "cache").as_posix())
    cpp = root / "narrow.cpp"
    cpp.write_bytes(narrow.read_bytes())
    binary = root / "test.exe"

    def run(*cmd, reject=None, reject_code=1):
        proc = subprocess.run(cmd, cwd=root, env=env, capture_output=True, timeout=60)
        if reject is None:
            ok = proc.returncode == 0
        else:
            ok = proc.returncode == reject_code and reject in proc.stderr
        if not ok:
            raise RuntimeError(f"{cmd}: {proc.returncode} {proc.stdout!r} {proc.stderr!r}")

    for coff, compiler in [(False, args.native), (True, args.coff)]:
        flags = [compiler.resolve(strict=True), "--cache=off", "-j1"]
        if coff:
            size = [*flags, "-std=c++17", "-fsyntax-only", tests / "windows-size.cpp"]
            math = [*flags, "-std=c++17", "-c", tests / "long-double-math.cpp", "-o", "math.obj"]
            run(*math, "-fx87-long-double", reject=b"incompatible with the Win64 ABI", reject_code=2)
            run(*math, "-fx87-long-double", "-fno-x87-long-double")
            run(*size, "-DEXPECT_ALIGN=16")
            run(*size, "-fnew-alignment=32", "-DEXPECT_ALIGN=32")
        namespace = [*flags, "-std=c++20", "-nostdinc++", "-fsyntax-only",
                     tests / "template-namespace.cpp"]
        run(*namespace)
        run(*namespace, "-DTEST_LEAK", reject=b"'Trait' does not name a type")
        run(*namespace, "-DTEST_CALLER", reject=b"'Internal' does not name a type")
        run(*flags, "-std=c++20", "-fsyntax-only", tables)
        run(*flags, "-std=c++20", "-fsyntax-only", "-DTEST_DANGLING", tables,
            reject=b"outside its lifetime")
        for opt in ("-O0", "-Os", "-O2", "-O3"):
            for name in ("find-last", "enumerate-live", "coroutine-storage"):
                case = [*flags, opt, "-std=c++23", tests / (name + ".cpp")]
                if coff:
                    run(*case, "-c", "-o", name + ".obj")
                else:
                    run(*case, "-o", binary)
                    run(binary)
            for src, standard in ((tables, "-std=c++20"), (narrow, "-std=c11"),
                                  (cpp, "-std=c++20"), (strings, "-std=c++20"),
                                  (tests / "enumerate-wide.cpp", "-std=c++23"),
                                  (tests / "long-double-math.cpp", "-std=c++17"),
                                  (tests / "complex-components.cpp", "-std=c++20")):
                if coff and src == strings:
                    # The exception and storage checks use the whole-program runtime.
                    continue
                cmd = [*flags, opt, standard]
                if src == cpp:
                    cmd.append("-DTEST_STD_MAX")
                if coff:
                    run(*cmd, "-c", src, "-o", "test.obj")
                    run("clang-cl", "/nologo", "-fuse-ld=lld", "test.obj", "/Fetest.exe",
                        "/link", "/defaultlib:libcmt", "/defaultlib:oldnames")
                else:
                    run(*cmd, src, "-o", binary)
                run(binary)
            print(compiler.name, opt, "OK")
