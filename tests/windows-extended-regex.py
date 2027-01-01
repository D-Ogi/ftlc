"""Verify the narrow C++ extended grammar in Win64 objects."""
import ctypes
from pathlib import Path
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
source = Path(__file__).with_name("extended-regex.cpp").read_text()
with tempfile.TemporaryDirectory() as work:
    def run(*cmd):
        sp.run(cmd, check=True, timeout=60, cwd=work)

    Path(work, "test.cpp").write_text(source)
    old = ctypes.windll.kernel32.SetErrorMode(0x8003)
    try:
        for opt in ("-O0", "-O3"):
            run(compiler, opt, "--cache=off", "--coff-exceptions", "-std=c++17", "-c", "test.cpp", "-o", "test.obj")
            run("clang-cl", "/nologo", "-fuse-ld=lld", "test.obj", "/Fetest.exe", "/link",
                "/defaultlib:libcmt", "/defaultlib:libcpmt", "/defaultlib:oldnames",
                "/defaultlib:kernel32", "/defaultlib:synchronization")
            run(Path(work, "test.exe"))
            print(opt, "Win64 extended regex passed")
    finally:
        ctypes.windll.kernel32.SetErrorMode(old)
