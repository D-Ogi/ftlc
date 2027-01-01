"""Check Win64 size types used in generic C++ code."""
from pathlib import Path
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
source = r"""
#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <type_traits>
#include <vector>

template<class T>
bool check(const T& t, size_t count) {
    static_assert(std::is_same_v<typename T::size_type, size_t>);
    static_assert(std::is_same_v<decltype(t.size()), size_t>);
    static_assert(std::is_same_v<decltype(t.max_size()), size_t>);
    return std::min(t.size(), count + 1) == count && t.max_size() >= count;
}
int main() {
    static_assert(sizeof(size_t) == 8 && sizeof(long) == 4);
    std::array<char, 9> a{};
    std::string s("with spaces");
    std::vector<int> v(3, 5);
    static_assert(std::is_same_v<decltype(s.length()), size_t>);
    static_assert(std::is_same_v<decltype(s.capacity()), size_t>);
    static_assert(std::is_same_v<decltype(v.capacity()), size_t>);
    if (!check(a, 9) || !check(s, 11) || !check(v, 3)) return 1;
    if (std::min(size_t(12), a.size() - 1u) != 8) return 2;
    if (std::min(s.size(), size_t(10)) != 10) return 3;
    if (std::min(v.capacity(), size_t(2)) != 2) return 4;
    std::string b("world");
    s.append(b, 1, 2);
    if (s != "with spacesor") return 5;
    s.assign(b, 1, 2);
    if (s != "or") return 6;
    s.replace(0, 1, b);
    if (s != "worldr") return 7;
    if (std::min(s.size(), s.find('x')) != 6) return 8;
    if (std::min(s.size(), +std::string::npos) != 6) return 9;
    if (std::min(s.size(), std::string_view(s).size()) != 6) return 10;
    int raw[4] = {};
    if (std::min(v.size(), std::size(raw)) != 3) return 11;
    char pair[2] = {};
    if (std::min(s.size(), s.copy(pair, 2, 1)) != 2 || pair[0] != 'o' || pair[1] != 'r') return 12;
    return 0;
}
"""
with tempfile.TemporaryDirectory() as work:
    def run(*cmd):
        sp.run(cmd, check=True, timeout=60, cwd=work)

    Path(work, "test.cpp").write_text(source)
    for opt in ("-O0", "-O3"):
        run(compiler, opt, "--cache=off", "--coff-exceptions", "-std=c++17", "-c", "test.cpp", "-o", "test.obj")
        run("clang-cl", "/nologo", "-fuse-ld=lld", "test.obj", "/Fetest.exe", "/link",
            "/defaultlib:libcmt", "/defaultlib:libcpmt", "/defaultlib:oldnames",
            "/defaultlib:kernel32", "/defaultlib:synchronization")
        run(Path(work, "test.exe"))
        print(opt, "Win64 container size checks passed")
