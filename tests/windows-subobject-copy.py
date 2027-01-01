"""Check Win64 subobject copies against a separate clang-cl caller."""
from pathlib import Path
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
common = r"""
using U = unsigned long long;
struct Cursor { U word; unsigned offset; };
struct Result { unsigned char seen; Cursor cursor; };
static_assert(sizeof(Result) == 24);
struct Bytes { unsigned char data[24]; };
extern "C" Result source(unsigned seed);
extern "C" U unpack(unsigned seed);
extern "C" U sample(Bytes in, unsigned index);
extern "C" U escape(Bytes in, unsigned index);
extern "C" U consume(const Bytes *in);
"""
subject = r"""
extern "C" U unpack(unsigned seed) {
    Result r = source(seed);
    Result copy = r;
    Cursor c = copy.cursor;
    return c.word ^ (U(c.offset) << 19) ^ copy.seen;
}

extern "C" U sample(Bytes in, unsigned index) {
    Bytes copy = in;
    unsigned char prefix[3], middle[12], tail[6];
    __builtin_memcpy(prefix, copy.data, sizeof(prefix));
    __builtin_memcpy(middle, copy.data + 5, sizeof(middle));
    __builtin_memcpy(tail, middle + 4, sizeof(tail));
    unsigned char overlap[8];
    __builtin_memcpy(overlap, copy.data + 14, sizeof(overlap));
    return prefix[index % 3] + 257ULL * tail[index % 6] + 65537ULL * overlap[index % 8];
}

extern "C" U escape(Bytes in, unsigned index) {
    Bytes copy = in;
    unsigned char tail[6];
    __builtin_memcpy(tail, copy.data + 9, sizeof(tail));
    Bytes other = copy;
    return tail[index % 6] ^ consume(&other) ^ (U(copy.data[index % 24]) << 55);
}
"""
caller = r"""
extern "C" Result source(unsigned seed) {
    return {static_cast<unsigned char>(seed), {seed * 0xd63056c1abcd217fULL, ~seed}};
}
extern "C" U consume(const Bytes *in) {
    U h = 1;
    for (unsigned i = 0; i < 24; ++i)
        h = h * 31337 + in->data[i];
    return h;
}
int main() {
    for (unsigned i = 0; i < 4096; ++i) {
        U expected = (i * 0xd63056c1abcd217fULL) ^ (U(~i) << 19) ^ (i & 255);
        if (unpack(i) != expected) return 1;
        Bytes b;
        for (unsigned j = 0; j < 24; ++j)
            b.data[j] = static_cast<unsigned char>(i * 37 + j * 19 + (i >> 5));
        U value = b.data[i % 3] + 257ULL * b.data[9 + i % 6] + 65537ULL * b.data[14 + i % 8];
        if (sample(b, i) != value) return 2;
        if (escape(b, i) != (b.data[9 + i % 6] ^ consume(&b) ^ (U(b.data[i % 24]) << 55))) return 3;
    }
    return 0;
}
"""

with tempfile.TemporaryDirectory() as tmp:
    def run(*cmd):
        return sp.check_output(cmd, cwd=tmp, timeout=30)

    Path(tmp, "caller.cpp").write_text(common + caller)
    Path(tmp, "subject.cpp").write_text(common + subject)
    run("clang-cl", "/nologo", "/O2", "/MT", "/std:c++17", "/c", "caller.cpp")
    for opt in ("-O0", "-O3"):
        run(compiler, opt, "--cache=off", "-std=c++17", "-c", "subject.cpp", "-o", "test.obj")
        run("clang-cl", "/nologo", "-fuse-ld=lld", "test.obj", "caller.obj", "/Fecheck.exe")
        run(Path(tmp, "check.exe"))
        print(opt, "4096 padded results and byte ranges passed")
    ir = run(compiler, "-O3", "--cache=off", "-std=c++17", "-c", "--emit-ir", "subject.cpp")
    body = ir.split(b"func unpack(", 1)[1].split(b"\n}", 1)[0]
    if body.count(b"Alloca #24") > 1 or b"MemCopy" in body:
        raise SystemExit("unpack still copies the result to a second local")
    print("Optimized unpack reads the returned fields directly")
