"""Check Win64 streams with UTF-16 paths and both binary and text files."""
import ctypes
from pathlib import Path
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
source = r"""
#include <fstream>
#include <string>
int main() {
    using mode = std::ios_base;
    const wchar_t* name = L"\u03a9 \u6771.bin";
    const char block[] = { 'x', '\r', '\n', 26, '\0', 'z' };
    std::ifstream missing(L"absent.bin");
    if (missing.is_open() || !missing.fail()) return 1;
    std::ofstream out(name, mode::binary);
    if (!out.is_open()) return 2;
    out.write(block, 6);
    if (!out || out.tellp() != 6) return 3;
    out.close();
    if (!out || out.is_open()) return 4;
    std::ofstream append;
    append.open(name, mode::app | mode::binary);
    append.put('!');
    append.close();
    if (!append) return 5;
    std::fstream f(name, mode::in | mode::out | mode::ate | mode::binary);
    if (!f || f.tellg() != 7) return 6;
    f.seekg(0);
    char b[7] = {};
    f.read(b, 7);
    if (!f || b[6] != '!') return 7;
    for (int i = 0; i < 6; ++i) if (b[i] != block[i]) return 8;
    f.seekp(5);
    f.put('q');
    f.seekg(-2, mode::end);
    if (f.get() != 'q' || f.peek() != '!') return 9;
    f.close();
    std::filebuf fb;
    if (fb.open(name, mode::out | mode::noreplace)) return 10;
    if (fb.open(name, mode::trunc | mode::app)) return 11;
    if (!fb.open(name, mode::in | mode::binary)) return 12;
    if (fb.open(name, mode::out)) return 13;
    if (!fb.close()) return 14;
    std::ofstream t("text.txt");
    t.write("ab\ncd\n", 6);
    if (!t || t.tellp() != 8) return 15;
    t.close();
    std::ifstream in(std::string("text.txt"));
    if (in.rdbuf()->in_avail() > 6) return 19;
    std::string line;
    if (!std::getline(in, line) || line != "ab") return 16;
    auto pos = in.tellg();
    if (pos != 4 || in.get() != 'c') return 17;
    in.seekg(pos);
    if (!std::getline(in, line) || line != "cd") return 18;
    in.close();
    std::fstream mixed("text.txt", mode::in | mode::out);
    if (!std::getline(mixed, line) || line != "ab") return 20;
    auto next = mixed.tellg();
    if (next != 4) return 25;
    mixed.seekp(next);
    mixed.put('Z');
    mixed.close();
    if (!mixed) return 21;
    std::ifstream edge("edge.txt");
    if (!std::getline(edge, line) || line.size() != 65527 || line[65526] != 'a') return 22;
    if (edge.tellg() != 65529 || edge.get() != 'b') return 23;
    std::ifstream big("large.dat", mode::binary);
    big.seekg(0x100000005LL);
    if (!big || big.tellg() != 0x100000005LL) return 24;
    return 0;
}
"""
with tempfile.TemporaryDirectory() as work:
    def run(*cmd):
        sp.run(cmd, check=True, timeout=60, cwd=work)

    Path(work, "test.cpp").write_text(source)
    old = ctypes.windll.kernel32.SetErrorMode(0x8003)
    try:
        for opt in ("-O0", "-O3"):
            run(compiler, opt, "--cache=off", "--coff-exceptions", "-std=c++23", "-c", "test.cpp", "-o", "test.obj")
            run("clang-cl", "/nologo", "-fuse-ld=lld", "test.obj", "/Fetest.exe", "/link",
                "/defaultlib:libcmt", "/defaultlib:libcpmt", "/defaultlib:oldnames",
                "/defaultlib:kernel32", "/defaultlib:synchronization")
            Path(work, "edge.txt").write_bytes(b"a" * 65527 + b"\r\nb")
            Path(work, "large.dat").write_bytes(b"")
            run(Path(work, "test.exe"))
            assert Path(work, "\u03a9 \u6771.bin").read_bytes() == b"x\r\n\x1a\x00q!"
            assert Path(work, "text.txt").read_bytes() == b"ab\r\nZd\r\n"
            print(opt, "Win64 file stream checks passed")
    finally:
        ctypes.windll.kernel32.SetErrorMode(old)
