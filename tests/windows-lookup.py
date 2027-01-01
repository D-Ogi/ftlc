"""Check C++ name lookup in external headers with the Win64 object compiler."""
from pathlib import Path
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
common = [compiler, "--cache=off", "-std=c++17", "-nostdinc++"]
outer = """
int pick(int x) { return x + 1; }
int align(int x, int y) { return x + y; }
"""
inner = """
namespace std {
    enum class alignment : unsigned {};
    enum direction { left, right };
    int pick(int x) { return x + 2; }
    inline int align(int x) { return x * 3; }
}
"""
body = """
static_assert(sizeof(::std::alignment) == sizeof(unsigned));
void use(int, ::std::alignment);
std::direction direction_value;
namespace std {
    struct token { int value; };
    int sentinel = 41;
    int by_enum(alignment a) { return int(a) + 1; }
    int by_type(token* t) { return t->value + 1; }
    namespace detail { int id(int v) { return v + 3; } }
}
namespace std {
    int check(int x) {
        return pick(x) + ::pick(x) * 2 + ::align(x, 2) * 3 + align(x) * 4;
    }
}
extern "C" int check(int v) {
    return ::std::check(v) + ::std::align(v) * 5 + align(v, 1) * 6
           + std::pick(v) * 7 + pick(v) * 8;
}
"""
client = """
extern "C" int check(int);
int pick(int);
namespace std {
    int pick(int);
    enum class alignment : unsigned {};
    struct token { int value; };
    extern int sentinel;
    int by_enum(alignment);
    int by_type(token*);
    namespace detail { int id(int); }
}
int main(void) {
    std::token t = { 41 };
    if (std::sentinel != 41 || std::by_enum(std::alignment(10)) != 11 ||
        std::by_type(&t) != 42 || std::detail::id(4) != 7) return 2;
    if (pick(1) != 2 || std::pick(1) != 3) return 3;
    for (int x = 0; x < 128; ++x)
        if (check(x) != 54*x+38) return 1;
    return 0;
}
"""

with tempfile.TemporaryDirectory() as out:
    def run(*cmd):
        sp.run(cmd, check=True, cwd=out, timeout=60)

    src = Path(out, "provider.cpp")
    Path(out, "check.cpp").write_text(client)
    for definitions in [outer + inner, inner + outer]:
        src.write_text(definitions + body)
        for opt in ["-O0", "-O3"]:
            run(*common, opt, "-c", src, "-o", "provider.obj")
            run("clang-cl", "/nologo", "-fuse-ld=lld", "/std:c++17", "check.cpp", "provider.obj", "/Fecheck.exe")
            run(Path(out, "check.exe"))
        for expr in ["std::align(1,2)", "::align(1)", "align(1)"]:
            src.write_text(definitions + "int bad() { return " + expr + "; }\n")
            p = sp.run([*common, "-fsyntax-only", src], capture_output=True, cwd=out, timeout=60)
            if p.returncode != 1 or b"error:" not in p.stderr or b"align" not in p.stderr:
                raise RuntimeError(f"Expected an overload diagnostic for {expr}: {p.stderr!r}")
print("External C++ namespace checks passed")
