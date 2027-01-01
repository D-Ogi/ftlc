"""Check the spelling of embedded file names in macros and builtins."""
from pathlib import Path
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
objects = "-c" in sys.argv[2:]
code = r"""#include <source_location>
#include <stdio.h>
const char* site(std::source_location at = std::source_location::current()) {
    return at.file_name();
}
#include "where.h"
int main() {
    puts(__FILE__);
    puts(__BASE_FILE__);
    puts(__builtin_FILE());
    puts(site());
    header();
    puts("unchanged build root");
    return 0;
}
"""
header = r"""void header() {
    puts(__FILE__);
    puts(__builtin_FILE());
    puts(site());
    puts(__BASE_FILE__);
#line 85 "virtual/other.cpp"
    puts(__FILE__);
    puts(__builtin_FILE());
    puts(site());
    if (__LINE__ != 88 || __builtin_LINE() != 88 || std::source_location::current().line() != 88) puts("bad line");
}
"""
with tempfile.TemporaryDirectory() as work:
    def run(*cmd):
        return sp.run(cmd, check=True, cwd=work, timeout=60, stdout=sp.PIPE).stdout

    for directory in ("build one", "build two"):
        path = Path(work, directory)
        path.mkdir()
        (path / "where.h").write_text(header)
        file = path / "unit.cpp"
        file.write_text(code)
        for option in ("", "-ffile-prefix-map=", "-fmacro-prefix-map="):
            root, virtual, flags = path.as_posix(), "virtual", []
            if option:
                other = "-fmacro-prefix-map=" if option == "-ffile-prefix-map=" else "-ffile-prefix-map="
                flags = [other + root + "=wrong", option + root + "=code",
                         option + "code=wrong", option + "virtual=generated"]
            source = file.as_posix() if directory == "build one" else str(file)
            common = [compiler, "--cache=off", "-std=c++20", "-O3", *flags, source]
            if objects:
                run(*common, "-c", "-o", "unit.obj")
                run("clang-cl", "/nologo", "-fuse-ld=lld", "unit.obj", "/Feunit.exe",
                    "/link", "/defaultlib:libcmt", "/defaultlib:oldnames", "/defaultlib:kernel32")
            else:
                run(*common, "-o", "unit.exe")
            if option:
                if root.encode() in (Path(work) / ("unit.obj" if objects else "unit.exe")).read_bytes():
                    raise RuntimeError(f"{directory}: {option} left an absolute file name")
                root, virtual = "code", "generated"
            main = root + "/unit.cpp"
            expected = [main] * 4 + [root + "/where.h"] * 3 + [main]
            expected += [virtual + "/other.cpp"] * 3 + ["unchanged build root"]
            actual = run(Path(work, "unit.exe")).decode().splitlines()
            if actual != expected:
                raise RuntimeError((directory, option, actual, expected))
        print(directory, "mapped and unmapped source names match")
