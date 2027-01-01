"""Check leading attributes after preprocessing, with a real warning as a control."""
from pathlib import Path
import re
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
body = """
#define IGNORE __attribute__((unused))
#define NESTED IGNORE
#define ALT __attribute__((__unused__))
#define AS_DECL(type, name) IGNORE type name
#ifdef __cplusplus
#define MAYBE [[maybe_unused]]
#define FOREIGN [[vendor::unused]]
#else
#define MAYBE IGNORE
#define FOREIGN
#endif
int f(int x) {
    IGNORE int first = x;
    NESTED unsigned second = x, third = x;
    ALT int *ptr = &x;
    MAYBE int optional = x;
    AS_DECL(int, nested) = x;
    IGNORE int local = x; UNMARKED
    return x;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    for ext, std in (("c", "c11"), ("cpp", "c++20")):
        src = Path(tmp, "input." + ext)
        for control in ("", "int missed = x;", "FOREIGN int missed = x;"):
            src.write_text(body.replace("UNMARKED", control), encoding="ascii")
            cmd = [compiler, "--cache=off", "-std=" + std, "-Wunused-variable", "-Werror",
                   "-c", src, "-o", "test.obj"]
            p = sp.run(cmd, cwd=tmp, capture_output=True, timeout=30)
            errors = re.findall(rb"error: unused variable '([^']+)'", p.stderr)
            if (not control and p.returncode) or (control and (not p.returncode or errors != [b"missed"])):
                raise RuntimeError(f"{std} control={control}: {p.returncode} {p.stderr!r}")
        print(std, "leading attributes and unmarked local OK")
