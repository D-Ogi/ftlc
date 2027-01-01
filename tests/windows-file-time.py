"""Verify Win64 file clock conversion and modification times with an independent reader."""
import ctypes
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import time

compiler = Path(sys.argv[1]).resolve(strict=True)
source = r"""
#include <filesystem>
namespace fs = std::filesystem;
using ns = std::chrono::nanoseconds;

int main() {
    std::error_code ec;
    fs::path name = fs::u8path("\xce\xa9 \xe6\x9d\xb1.dat");
    auto absent = fs::last_write_time("absent.dat", ec);
    if (!ec || absent != fs::file_time_type::min()) return 1;
    auto read = fs::last_write_time(name, ec);
    if (ec || read.time_since_epoch().count() != 1600000000123456700LL) return 2;
    fs::last_write_time("old.dat", fs::file_time_type(ns(-500LL)), ec);
    if (ec || fs::last_write_time("old.dat").time_since_epoch().count() != -500) return 3;
    fs::last_write_time("absent.dat", read, ec);
    if (!ec) return 4;
    fs::last_write_time(name, read + ns(100), ec);
    if (ec || fs::last_write_time(name).time_since_epoch().count() != 1600000000123456800LL) return 5;
    fs::last_write_time("now.dat", fs::file_time_type::clock::now());
    return 0;
}
"""
with tempfile.TemporaryDirectory() as work:
    def run(*cmd):
        sp.run(cmd, check=True, timeout=60, cwd=work)

    Path(work, "test.cpp").write_text(source)
    f = Path(work, "\u03a9 \u6771.dat")
    f.write_bytes(b"keep")
    now = Path(work, "now.dat")
    now.touch()
    previous = Path(work, "old.dat")
    previous.touch()
    old = ctypes.windll.kernel32.SetErrorMode(0x8003)
    try:
        for opt in ("-O0", "-O3"):
            run(compiler, opt, "--cache=off", "--coff-exceptions", "-std=c++17", "-c", "test.cpp", "-o", "test.obj")
            run("clang-cl", "/nologo", "-fuse-ld=lld", "test.obj", "/Fetest.exe", "/link",
                "/defaultlib:libcmt", "/defaultlib:libcpmt", "/defaultlib:oldnames",
                "/defaultlib:kernel32", "/defaultlib:synchronization")
            os.utime(f, ns=(1600000000000000000, 1600000000123456700))
            os.utime(previous, ns=(0, 0))
            before = time.time_ns()
            run(Path(work, "test.exe"))
            assert before - 1000000 <= now.stat().st_mtime_ns <= time.time_ns() + 1000000
            assert f.stat().st_mtime_ns == 1600000000123456800
            assert previous.stat().st_mtime_ns == -500
            assert f.read_bytes() == b"keep"
            assert not Path(work, "absent.dat").exists()
            print(opt, "Win64 file times passed")
    finally:
        ctypes.windll.kernel32.SetErrorMode(old)
