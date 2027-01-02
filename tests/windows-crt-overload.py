"""Resolve Win64 CRT calls in the presence of global C++ overloads."""
from pathlib import Path
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
source = """
extern "C" double pow(double, double);
extern "C" double atan2(double, double);
extern "C" double cos(double);

// No CRT declaration for sin. Only this template should participate.
template<class T> double sin(T) { return 11.0; }
extern "C" double only_template(double x) { return sin(x); }
extern "C" double only_crt(double x) { return cos(x); }

template<class T, class U> double pow(T x, U n) {
    return pow(double(x), double(n));
}

template<class T, class U> double atan2(T, U) {
    return 17.0;
}

extern "C" double direct(double x, double n) { return pow(x, n); }
extern "C" double forward(double x, unsigned short n) { return pow(x, n); }
extern "C" double exact(double x, double y) { return atan2(x, y); }
extern "C" double mixed(double x, int y) { return atan2(x, y); }
extern "C" double forced(double x, double y) { return atan2<>(x, y); }
"""
check = """
double direct(double, double);
double forward(double, unsigned short);
double exact(double, double);
double mixed(double, int);
double forced(double, double);
double only_template(double);
double only_crt(double);
int main(void) {
    if (direct(2.0, -2.0) != 0.25) return 1;
    if (forward(0.5, 0) != 1.0) return 2;
    if (forward(0.5, 3) != 0.125) return 3;
    if (exact(0.0, 1.0) != 0.0) return 4;
    if (mixed(0.0, 1) != 17.0) return 5;
    if (forced(0.0, 1.0) != 17.0) return 6;
    if (only_template(0.0) != 11.0) return 7;
    if (only_crt(0.0) != 1.0) return 8;
    return 0;
}
"""

with tempfile.TemporaryDirectory(prefix="ftlc crt ") as tmp:
    def run(*cmd):
        return sp.check_output(cmd, cwd=tmp, text=True, timeout=30)

    Path(tmp, "subject.cpp").write_text(source)
    Path(tmp, "caller.c").write_text(check)
    run("clang-cl", "/nologo", "/O2", "/MT", "/c", "caller.c")
    for opt in ("-O0", "-O3"):
        run(compiler, opt, "--cache=off", "-c", "subject.cpp", "-o", "subject.obj")
        symbols = run("llvm-nm", "--undefined-only", "subject.obj").split()
        if not {"pow", "atan2", "cos"}.issubset(symbols):
            raise RuntimeError(f"{opt}: missing CRT overload: {symbols}")
        if "sin" in symbols:
            raise RuntimeError(f"{opt}: undeclared CRT overload")
        run("clang-cl", "/nologo", "-fuse-ld=lld", "subject.obj", "caller.obj", "/Fecheck.exe")
        sp.run([Path(tmp, "check.exe")], cwd=tmp, timeout=5, check=True)
