"""Black-box checks for the standalone logic plugin. Pass its executable."""
from itertools import product
import json
import operator
import os
from pathlib import Path
import subprocess
import sys
import tempfile

exe = Path(sys.argv[1]).resolve(strict=True)
ops = {"<": operator.lt, "<=": operator.le, ">": operator.gt, ">=": operator.ge,
       "==": operator.eq, "!=": operator.ne}
reverse = {"<": ">", ">": "<", "<=": ">=", ">=": "<=", "==": "==", "!=": "!="}


def run(*args, rc=0, tool=exe):
    proc = subprocess.run([tool, *args], cwd=root, env=env, capture_output=True, timeout=60)
    if proc.returncode != rc:
        raise AssertionError((args, proc.returncode, proc.stderr[:1000]))
    return proc


def diagnostics(*args, rc=0):
    proc = run("--diagnostics-format=json", *args, rc=rc)
    return [json.loads(line) for line in proc.stderr.splitlines()]


def logic(items):
    return [(e["line"], e["message"].split()[0]) for e in items if e.get("flag") == "-Wplugin-logic"]


def matrix(suffix, signed):
    # For cuts strictly inside this domain, all values outside it compare
    # like its nearest endpoint. Enumerate the domain independently.
    values = range(-3, 5) if signed else range(6)
    cuts = [-2, 0, 3] if signed else [1, 2, 4]
    ty = "int" if signed else "unsigned"
    rows = []
    expected = []

    def comp(op, cut, rev):
        lit = str(cut) + ("" if signed else "u")
        return f"{lit} {reverse[op]} n" if rev else f"n {op} {lit}"

    for a, b, x, y, rev in product(ops, ops, cuts, cuts, range(4)):
        left, right = comp(a, x, rev & 1), comp(b, y, rev & 2)
        pairs = [(ops[a](n, x), ops[b](n, y)) for n in values]
        cases = [
            (f"return {left} && {right};", (True, True), "[logic-contradiction]"),
            (f"return {left} || {right};", (False, False), "[logic-tautology]"),
            (f"if ({left}) return 1; else if ({right}) return 2; return 3;",
             (False, True), "[logic-shadowed]"),
        ]
        for body, witness, rule in cases:
            line = len(rows) + 1
            rows.append(f"int f{line}({ty} n) {{ {body} }}")
            if witness not in pairs:
                expected.append((line, rule))
    src = root / ("matrix." + suffix)
    src.write_text("\n".join(rows) + "\n")
    actual = logic(diagnostics("-Wno-duplicated-cond", src))
    if sorted(actual) != expected:
        delta = sorted(set(actual) ^ set(expected))
        raise AssertionError((suffix, ty, len(actual), len(expected),
                              [(item, rows[item[0]-1]) for item in delta[:5]]))
    print(suffix, ty, len(rows), "cases", len(actual), "warnings")


def boundaries(suffix):
    src = root / ("edges." + suffix)
    src.write_text("""int a(unsigned n){return n>=4294967295u && n==0u;}
int b(long long n){return n < 9223372036854775807LL || n==9223372036854775807LL;}
int c(unsigned long long n){return n < 1ULL && n == 18446744073709551615ULL;}
int d(int n){return n <= (-2147483647 - 1) && n > (-2147483647 - 1);}
int e(int n){return n==-1 && n==4294967295u;}
int f(int n){return n<0 && n>1u;}
int g(int n,int m){return n==1 && m==2;}
int h(int n){return n++==1 && n==2;}
int i(int n){return n==257 && (unsigned char)n==1;}
int j(volatile int *p){return *p==1 && *p==2;}
int k(int n){volatile int v=n;return v==1 && v==2;}
int read_next(void);
int l(void){return read_next()==1 && read_next()==2;}
int m(int n){if(n==1)return 1;else if(n==1)return 2;return 0;}
int o(int n){if(n==1)return 1;else if(1==n)return 2;return 0;}
""")
    items = diagnostics(src)
    expected = [(1, "[logic-contradiction]"), (2, "[logic-tautology]"),
                (3, "[logic-contradiction]"), (4, "[logic-contradiction]")]
    shadowed = "[logic-shadowed]"
    assert sorted(logic(items)) == expected + [(15, shadowed)], items
    assert [e["line"] for e in items if e.get("flag") == "-Wduplicated-cond"] == [14]
    assert sorted(logic(diagnostics("-Wno-duplicated-cond", src))) == expected + [(14, shadowed), (15, shadowed)]
    assert not logic(diagnostics("-Wno-plugin-logic", src))


def integration():
    a = root / "input one.txt"
    b = root / "input two.txt"
    c = root / "third.c"
    a.write_text("#ifdef __cplusplus\n#error expected C\n#endif\nint a(int n){return n==1 && n==2;}\n")
    b.write_text("#ifndef __cplusplus\n#error expected C++\n#endif\nint b(int n){return n!=1 || n!=2;}\n")
    c.write_text("int c(int n){if(n<5)return 1;\nelse if(n<2)return 2;return 0;}\n")
    args = ["-x", "c", a, "-xc++", b, "-x", "none", c]
    items = diagnostics(*args)
    assert logic(items) == [(4, "[logic-contradiction]"), (4, "[logic-tautology]"),
                            (2, "[logic-shadowed]")], items
    assert [e["notes"][0]["line"] for e in items if e["message"].startswith("[logic-shadowed]")] == [1]
    assert len(logic(diagnostics("-xc", a, a))) == 2
    errors = diagnostics("-Werror=plugin-logic", *args, rc=1)
    assert logic(errors) == logic(items) and all(e["severity"] == "error" for e in errors)
    bad = root / "bad.c"
    bad.write_text("int broken(void) { return ; ; . }\n")
    assert logic(diagnostics(bad, c, rc=1)) == [(2, "[logic-shadowed]")]
    assert b"[logic-shadowed]" in run("bad.obj", c, rc=2).stderr
    rsp = root / "flags.rsp"
    rsp.write_text('-xc "input one.txt" -xc++ "input two.txt"\n')
    assert logic(diagnostics("@flags.rsp")) == logic(items)[:2]
    header = root / "forced.h"
    header.write_text("#define LIMIT 2\n")
    probe = root / "options.c"
    probe.write_text("#ifdef REMOVE_ME\n#error bad flags\n#endif\nint probe(int n){return n==LIMIT && n==OTHER;}\n")
    defs = ["-D", "REMOVE_ME", "-U", "REMOVE_ME", "-I", root, "-include", header]
    assert logic(diagnostics(*defs, "-DOTHER=3", probe, probe)) == [(4, "[logic-contradiction]")] * 2
    assert not logic(diagnostics(*defs, "-DOTHER=2", probe))
    (root / "system.h").write_text("int from_header(int n){return n==1 && n==2;}\n")
    probe.write_text("#include <system.h>\n")
    assert logic(diagnostics("-I", root, probe)) == [(1, "[logic-contradiction]")]
    assert not logic(diagnostics("-isystem", root, probe))
    for opts in (("-o", "result.obj", c), ("-c", c), ("-x",), ("-x", "assembler", c)):
        run(*opts, rc=2)
    assert not (root / "result.obj").exists()
    if len(sys.argv) > 2:
        compiler = Path(sys.argv[2]).resolve(strict=True)
        obj = root / "compiled.obj"
        flags = ["--cache=off", "-c", c, "-o", obj]
        assert b"[logic-shadowed]" in run(*flags, tool=compiler).stderr
        data = obj.read_bytes()
        assert data[:2] == b"\x64\x86"
        assert b"[logic-shadowed]" not in run("-Wno-plugin-logic", *flags, tool=compiler).stderr
        assert data == obj.read_bytes()
        run("-Werror=plugin-logic", "-c", c, "-o", "failed.obj", rc=1, tool=compiler)
        assert not (root / "failed.obj").exists()
        print("Win64 compiler, warning policy and COFF output OK")


with tempfile.TemporaryDirectory(prefix="logic test ") as folder:
    root = Path(folder)
    env = dict(os.environ, TEMP=folder, TMP=folder, TMPDIR=root.as_posix(), FTLC_CACHE_DIR=folder)
    assert b"logic" in run("--plugins").stdout
    integration()
    for ext in ("c", "cpp"):
        boundaries(ext)
    print("CLI, mixed translation units, boundary and negative cases OK")
    for ext, sign in product(("c", "cpp"), (False, True)):
        matrix(ext, sign)
