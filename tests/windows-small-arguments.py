"""Pass 1, 2, 4 and 8 byte aggregates between Win64 compilers in both directions."""
from pathlib import Path
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
common = r"""
using U = unsigned long long;
struct A { unsigned char bits; };
struct B { unsigned short bits; };
struct C { unsigned bits; };
struct D { U bits; };
struct Fields { signed char lo; unsigned char mid; unsigned short hi; };
static_assert(sizeof(Fields) == 4);
extern "C" int score(Fields);
struct Sink {
    virtual U apply(C c, D d, B b, A a) = 0;
};
extern "C" U direct(A, B, C, D, C, B, A, D);
using Fn = U (*)(A, B, C, D, C, B, A, D);
extern "C" Fn function();
extern "C" Sink *sink();
"""
callee = r"""
extern "C" int score(Fields x) {
    return x.lo * 257 + x.mid * 31 + x.hi;
}
static U pack(A a, B b, C c, D d) {
    return d.bits ^ (U(c.bits) << 24) ^ (U(b.bits) << 8) ^ a.bits;
}
extern "C" U direct(A a, B b, C c, D d, C e, B f, A g, D h) {
    return pack(a,b,c,d) + 3 * pack(g,f,e,h);
}
struct Target : Sink {
    U apply(C c, D d, B b, A a) override { return pack(a,b,c,d); }
};
extern "C" Fn function() { return direct; }
extern "C" Sink *sink() { static Target t; return &t; }
"""
caller = r"""
int main() {
    Fn fn = function();
    Sink *s = sink();
    for (unsigned i = 0; i < 2048; ++i) {
        U x = i == 0 ? 0 : i == 1 ? ~0ULL : i * 0x99717d699d3a6a55ULL;
        U y = ~x;
        A a{(unsigned char)x}, g{(unsigned char)y};
        B b{(unsigned short)(x >> 8)}, f{(unsigned short)(y >> 8)};
        C c{(unsigned)(x >> 24)}, e{(unsigned)(y >> 24)};
        D d{x<<7}, h{y<<3};
        U mask = (1ULL<<56)-1;
        U want = (x << 7) ^ (x & mask);
        U both = want + 3 * ((y << 3) ^ (y & mask));
        int lo = int(x & 255) - 128;
        unsigned mid = unsigned((x >> 8) & 255);
        unsigned hi = unsigned((x >> 16) & 65535);
        Fields fields{(signed char)lo, (unsigned char)mid, (unsigned short)hi};
        if (score(fields) != lo * 257 + int(mid) * 31 + int(hi)) return 4;
        if (direct(a,b,c,d,e,f,g,h) != both) return 1;
        if (fn(a,b,c,d,e,f,g,h) != both) return 2;
        if (s->apply(c,d,b,a) != want) return 3;
    }
    return 0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    def run(*cmd):
        sp.run(cmd, check=True, cwd=tmp, timeout=30)
    for name, body in (("caller", caller), ("callee", callee)):
        path = Path(tmp, name + ".cpp")
        path.write_text(common + body)
        run("clang-cl", "/nologo", "/O2", "/MT", "/std:c++17", "/c", path, "/Fo" + name + ".obj")
    for opt in ("-O0", "-O3"):
        for name, other in (("caller", "callee"), ("callee", "caller")):
            run(compiler, opt, "--cache=off", "-std=c++17", "-c", name + ".cpp", "-o", "test.obj")
            run("clang-cl", "/nologo", "-fuse-ld=lld", "test.obj", other + ".obj", "/Fecheck.exe")
            run(Path(tmp, "check.exe"))
            print(opt, name, "2048 direct, indirect and virtual calls each passed")
    Path(tmp, "together.cpp").write_text(common + callee + caller)
    run(compiler, "-O3", "--cache=off", "-std=c++17", "-c", "together.cpp", "-o", "both.obj")
    run("clang-cl", "/nologo", "-fuse-ld=lld", "both.obj", "/Feboth.exe", "/link",
        "/defaultlib:libcmt.lib", "/defaultlib:libcpmt.lib", "/defaultlib:oldnames.lib")
    run(Path(tmp, "both.exe"))
    print("-O3 single translation unit passed")
