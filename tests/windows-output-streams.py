"""Verify the hosted Win64 output streams in separately compiled clients."""
from pathlib import Path
import ctypes
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
provider = Path(__file__).resolve().parents[1] / "src/os/windows/sdk_streams.cpp"
peer = r"""
#include <iostream>
std::ostream* shared() { return &std::cout; }
int reserve_slot() { return std::ios_base::xalloc(); }
#ifdef TEST_EH
bool check_fail() {
    try { std::cout.setstate(std::ios_base::failbit); }
    catch (const std::ios_base::failure&) { return true; }
    return false;
}
#endif
void emit() { std::cout << 32 << '\n'; std::cerr << "errors\n"; }
"""
main = r"""
#include <iostream>
std::ostream* shared();
void emit();
int reserve_slot();
bool check_fail();
struct Begin { Begin() { std::cout << "start\n"; } } begin;
int main() {
    if (&std::cout != shared() || std::cerr.tie() != &std::cout) return 1;
    if ((std::cerr.flags() & std::ios_base::unitbuf) == 0) return 2;
    std::cout.write("a\0b",3).put('\n');
    std::cout.width(4);
    emit();
    std::clog << "log\n" << std::flush;
    std::cout << -123 << std::endl;
    if (!std::cout || !std::cerr || !std::clog) return 3;
#ifdef TEST_EH
    std::cout.exceptions(std::ios_base::failbit);
    if (!check_fail()) return 4;
    std::cout.exceptions(std::ios_base::goodbit);
    std::cout.clear();
#endif
    int a = std::ios_base::xalloc(), b = reserve_slot();
    if (a == b) return 5;
}
"""
with tempfile.TemporaryDirectory() as out:
    def run(*cmd):
        return sp.run(cmd, check=True, cwd=out, timeout=60, stdout=sp.PIPE).stdout

    Path(out, "main.cpp").write_text(main)
    Path(out, "peer.cpp").write_text(peer)
    previous = ctypes.windll.kernel32.SetErrorMode(0x8003)
    try:
        for opt in ("-O0", "-O3"):
            for eh in ([], ["--coff-exceptions", "-DTEST_EH"]):
                for name, file in (("streams", provider), ("peer", "peer.cpp"), ("main", "main.cpp")):
                    run(compiler, "-c", "--cache=off", "-std=c++20", opt, *eh, file, "-o", name + ".obj")
                linker = ["clang-cl", "/nologo", "-fuse-ld=lld"]
                options = ["/link", "/defaultlib:libcmt", "/defaultlib:libcpmt",
                           "/defaultlib:oldnames", "/defaultlib:kernel32", "/defaultlib:synchronization"]
                missing = sp.run([*linker, "main.obj", "peer.obj", "/Femissing.exe", *options],
                                 cwd=out, capture_output=True, timeout=60)
                if not missing.returncode or b"__ftlc_win64_cout" not in missing.stdout + missing.stderr:
                    raise RuntimeError("expected an unresolved output stream without the provider")
                for order in (["main.obj", "peer.obj"], ["peer.obj", "main.obj"]):
                    run(*linker, "streams.obj", *order, "/Fecheck.exe", *options)
                    r = sp.run([Path(out, "check.exe")], capture_output=True, timeout=10)
                    if (r.returncode or r.stdout != b"start\r\na\x00b\r\n  32\r\n-123\r\n"
                            or r.stderr != b"errors\r\nlog\r\n"):
                        raise RuntimeError((opt, eh, order, r.returncode, r.stdout, r.stderr))
                print(opt, eh, "Win64 output stream checks passed")
    finally:
        ctypes.windll.kernel32.SetErrorMode(previous)
