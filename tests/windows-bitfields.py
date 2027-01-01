"""Compare the Win64 layout and use of bit-fields with clang-cl."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
records = r"""
enum Shape { Flat, Cube };
struct Header { unsigned short a; unsigned char b, c, d; enum Shape kind:8; unsigned pitch, height; unsigned long long offset; };
struct Mixed { unsigned char a:4; unsigned b:5; unsigned short c:3; unsigned char d; };
struct Same { char a; unsigned b:6; int c:20; unsigned d:8; char e; };
struct Empty { char a; unsigned :0; char b; };
struct Split { char a; unsigned char b:2; unsigned :0; char c; };
struct Blank { char a; unsigned :2; char b; };
struct End { unsigned char a:1; unsigned :0; };
struct Twice { char a; unsigned char b:2; unsigned :0; unsigned long long :0; char c; };
union Choice { unsigned a:7; unsigned short b:5; unsigned char c; };
#pragma pack(push,1)
struct Compact { char a; unsigned b:5; unsigned c:13; unsigned char d:2; char e; };
struct PackedSplit { char a; unsigned char b:2; unsigned :0; char c; };
#pragma pack(pop)
struct Skip { unsigned a:32; unsigned :4; unsigned b:28; unsigned char c; };
struct Wide { unsigned long long a:40, b:24, c:1; char tail; };

"""
provider = r"""
#ifdef __cplusplus
extern "C"
#endif
void layout(unsigned *p, struct Header *h, struct Mixed *m, struct Same *s,
            struct Compact *c, union Choice *u) {
#define REPORT(t, last) *p++ = sizeof(t); *p++ = __alignof__(t); *p++ = __builtin_offsetof(t, last)
    REPORT(struct Header, pitch);
    REPORT(struct Header, offset);
    REPORT(struct Mixed, d);
    REPORT(struct Same, e);
    REPORT(struct Empty, b);
    REPORT(struct Split, c);
    REPORT(struct Blank, b);
    REPORT(struct Twice, c);
    REPORT(union Choice, c);
    REPORT(struct Compact, e);
    REPORT(struct PackedSplit, c);
    *p++ = sizeof(struct End);
    *p++ = __alignof__(struct End);
    REPORT(struct Skip, c);
    REPORT(struct Wide, tail);
    if (!h) return;
    h->kind = Cube;
    h->pitch = 128;
    h->offset = 0x1234567887654321ULL;
    m->a = 11;
    m->b = 22;
    m->c = 5;
    m->d = 17;
    s->b = 27;
    s->c = -39;
    s->d = 157;
    s->e = 66;
    c->b = 13;
    c->c = 1234;
    c->d = 3;
    c->e = 45;
    u->a = 119;
}

#ifdef __cplusplus
extern "C"
#endif
int read_back(const struct Skip *s, const struct Wide *w, const struct Compact *p) {
    return s->a == 0xfedcba98u && s->b == 0xabcdef0u && s->c == 213 &&
           w->a == 0xabcde12345ULL && w->b == 0x876543 && w->c == 1 && w->tail == 47 &&
           p->b == 21 && p->c == 6500 && p->d == 2 && p->e == 71;
}
"""
client = r"""
#include <stdio.h>
void layout(unsigned *, struct Header *, struct Mixed *, struct Same *, struct Compact *, union Choice *);
int read_back(const struct Skip *, const struct Wide *, const struct Compact *);
int main(void) {
    unsigned sizes[41] = {0};
    struct Skip skip = {0};
    struct Wide wide = {0};
    struct Compact packed = {0};
    layout(sizes, NULL, NULL, NULL, NULL, NULL);
    for (unsigned i = 0; i < 41; ++i) printf("%u ", sizes[i]);
    if (sizes[0] != sizeof(struct Header) || sizes[6] != sizeof(struct Mixed) ||
        sizes[9] != sizeof(struct Same) || sizes[24] != sizeof(union Choice) ||
        sizes[27] != sizeof(struct Compact) || sizes[35] != sizeof(skip) ||
        sizes[38] != sizeof(wide)) return 0;
    skip.a = 0xfedcba98u;
    skip.b = 0xabcdef0u;
    skip.c = 213;
    wide.a = 0xabcde12345ULL;
    wide.b = 0x876543;
    wide.c = 1;
    wide.tail = 47;
    packed.b = 21;
    packed.c = 6500;
    packed.d = 2;
    packed.e = 71;
    if (!read_back(&skip, &wide, &packed)) return 1;
    struct Header h = {0};
    struct Mixed m = {0};
    struct Same s = {0};
    struct Compact c = {0};
    union Choice u = {0};
    layout(sizes, &h, &m, &s, &c, &u);
    printf("\n%d %u %llu %d %d %d %d %d %d %d %d %d %d %d %d %d\n",
           h.kind, h.pitch, h.offset, m.a, m.b, m.c, m.d, s.b, s.c, s.d, s.e, c.b, c.c, c.d, c.e, u.a);
    return 0;
}
"""

with tempfile.TemporaryDirectory(prefix="ftlc layout ") as folder:
    root = Path(folder)
    env = dict(os.environ, TEMP=folder, TMP=folder, TMPDIR=root.as_posix(), FTLC_CACHE_DIR=folder)

    def run(*cmd):
        return subprocess.check_output(cmd, cwd=root, env=env, timeout=30)

    def output(obj):
        run("clang-cl", "/nologo", "/O2", "/MT", "-fuse-ld=lld",
            "client.c", obj, "/Feclient.exe")
        return run(root / "client.exe").decode().strip()

    (root / "client.c").write_text(records + client, encoding="ascii")
    for language, standard in (("c", "c11"), ("cpp", "c++20")):
        name = "provider." + language
        (root / name).write_text(records + provider, encoding="ascii")
        run("clang-cl", "/nologo", "/O2", "/MT", "/std:" + standard, "/c", name, "/Foref.obj")
        expected = output("ref.obj")
        if len(expected.split()) != 57:
            raise RuntimeError("incomplete reference output")
        for opt in ("-O0", "-O3"):
            run(compiler, opt, "--cache=off", "-std=" + standard, "-c", name, "-o", "result.obj")
            actual = output("result.obj")
            if actual != expected:
                raise RuntimeError(f"{standard} {opt}\nclang-cl: {expected}\nFTLC: {actual}")
            print(standard, opt, "OK")
