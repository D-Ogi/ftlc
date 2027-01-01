"""Verify Win64 size_t output and range checks in C++ numeric conversions."""
from pathlib import Path
import ctypes
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
source = r"""
#include <string>
#include <stdexcept>
#include <cstddef>
#include <type_traits>
#include <cerrno>
int main() {
    static_assert(sizeof(size_t) == 8);
    static_assert(sizeof(long) == 4);
    size_t i = ~size_t(0);
    static_assert(std::is_same_v<decltype(std::stol(std::string())), long>);
    static_assert(std::is_same_v<decltype(std::stoul(std::wstring())), unsigned long>);
    errno = 7;
    if (std::stoull(std::string("18446744073709551615x"), &i) != 18446744073709551615ULL || i != 20) return 1;
    // FTLC preserves the previous errno after a successful conversion.
    if (errno != 7) return 2;
    if (std::stoll(std::string("-4294967297?"), &i) != -4294967297LL || i != 11) return 3;
    if (std::stoul(std::string("ffffffff"), &i, 16) != 4294967295UL || i != 8) return 4;
    if (std::stol(std::string("-17"), &i) != -17 || i != 3) return 5;
    if (std::stoi(std::string("  +21."), &i) != 21 || i != 5) return 6;
    if (std::stod(std::string("4.25!"), &i) != 4.25 || i != 4) return 7;
    if (std::stof(std::string("3.5"), &i) != 3.5f || i != 3) return 8;
    if (std::stold(std::string("2.50f"), &i) != 2.5L || i != 4) return 9;
    if (std::stoull(std::wstring(L"0x100000001:"), &i, 0) != 4294967297ULL || i != 11) return 10;
    i = 123456789012ULL;
    try { (void)std::stoull(std::string("18446744073709551616"), &i); return 11; }
    catch (const std::out_of_range&) {}
    try { (void)std::stol(std::string("2147483648"), &i); return 12; }
    catch (const std::out_of_range&) {}
    try { (void)std::stoul(std::string("4294967296"), &i); return 13; }
    catch (const std::out_of_range&) {}
    try { (void)std::stoll(std::string("-9223372036854775809"), &i); return 14; }
    catch (const std::out_of_range&) {}
    try { (void)std::stoull(std::string("x"), &i); return 15; }
    catch (const std::invalid_argument&) {}
    try { (void)std::stod(std::string("1e9999"), &i); return 17; }
    catch (const std::out_of_range&) {}
    if (i != 123456789012ULL) return 16;
    if (std::stoll(std::wstring(65536, L'0') + L"42!", &i) != 42 || i != 65538) return 18;
    return 0;
}
"""
with tempfile.TemporaryDirectory() as work:
    def run(*cmd):
        sp.run(cmd, check=True, timeout=60, cwd=work)

    Path(work, "test.cpp").write_text(source)
    Path(work, "bare.cpp").write_text(
        '#include <string>\nint main() { return std::stoull(std::string("42")) != 42; }\n'
    )
    old = ctypes.windll.kernel32.SetErrorMode(0x8003)
    try:
        for opt in ("-O0", "-O3"):
            run(compiler, opt, "--cache=off", "-std=c++17", "-c", "bare.cpp", "-o", "bare.obj")
            run(compiler, opt, "--cache=off", "--coff-exceptions", "-std=c++17", "-c", "test.cpp", "-o", "test.obj")
            for name in ("bare", "test"):
                run("clang-cl", "/nologo", "-fuse-ld=lld", name + ".obj", "/Fe" + name + ".exe", "/link",
                    "/defaultlib:libcmt", "/defaultlib:libcpmt", "/defaultlib:oldnames",
                    "/defaultlib:kernel32", "/defaultlib:synchronization")
                run(Path(work, name + ".exe"))
            print(opt, "Win64 string conversions passed")
    finally:
        ctypes.windll.kernel32.SetErrorMode(old)
