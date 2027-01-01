"""Compare cached and fresh builds of edited tables with the native x64 compiler."""
from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile

tool = Path(sys.argv[1]).resolve(strict=True)


def source(count, edit):
    # Two string relocations per record. Exercise changes to data, strings,
    # pointer targets and offsets, both directly and via a second table.
    label = "B" if edit == 2 else "A"
    num = 43 if edit == 1 else 11
    offset = 2 if edit == 4 else 0
    selected = "b" if edit == 3 else "a"
    entries = [f'{{"A{i}","c{i}",{i}}}' for i in range(count)]
    entries[1] = f'{{"{label}1","c1",{num}}}'
    text = r"""
#include <stdio.h>
struct Item {const char *name, *desc; int value;};
struct Slice {const struct Item *base; const int *extra;};
static const int a = 7, b = 13;
static const struct Item data[] = { RECORDS };
static const struct Slice slices[] = {
    { data + OFFSET, &TARGET }, {data, &b}
};
static volatile unsigned index_value = 1;
__attribute__((noinline)) int direct(unsigned i) {
    return data[i].name[0] + data[i].value + data[i].desc[0] + "A1"[i&1];
}
__attribute__((noinline)) int indirect(unsigned i, unsigned j) {
    return slices[j].base[i].value + *slices[j].extra;
}
int main(void) {
    unsigned i = index_value;
    printf("%d %d %d\n", direct(i), indirect(i, i-1), indirect(i, i));
    return 0;
}
"""
    text = text.replace("RECORDS", ",\n".join(entries)).replace("OFFSET", str(offset)).replace("TARGET", selected)
    return text, (ord(label) + num + ord("c") + ord("1"),
                  (3 if offset else num) + (13 if edit == 3 else 7), num + 13)


def build(mode, jobs, expected):
    cmd = [tool, "-O3", jobs, mode, "input.c", "-o", out.name]
    proc = subprocess.run(cmd, env=env, cwd=root, capture_output=True, timeout=60)
    if proc.returncode:
        raise AssertionError((cmd, proc.stderr[-1000:]))
    result = subprocess.check_output([out], cwd=root, env=env, timeout=10)
    assert tuple(map(int, result.split())) == expected, (expected, result)
    return out.read_bytes(), proc.stderr


for jobs in ("-j1", "-j4"):
    with tempfile.TemporaryDirectory(prefix="table test ") as temp:
        root = Path(temp)
        out = root / ("check.exe" if os.name == "nt" else "check")
        env = dict(os.environ, TEMP=temp, TMP=temp, TMPDIR=root.as_posix(),
                   FTLC_CACHE_DIR=(root / "cache").as_posix(), FTLC_CACHE_VERIFY="1")
        for variable in ("FTLC_NOCACHE", "FTLC_OPTMEMO", "FTLC_RTMEMO_RECORD"):
            env.pop(variable, None)
        hits = 0
        for count in (511, 512, 513):
            for edit in (0, 1, 2, 3, 4, 0):
                text, expected = source(count, edit)
                (root / "input.c").write_text(text)
                cached, log = build("--cache", jobs, expected)
                fresh, _ = build("--cache=off", jobs, expected)
                assert cached == fresh, (jobs, count, edit)
                hits += sum(map(int, re.findall(rb"function code cache: (\d+) reused", log)))
        assert hits, "no verified function cache hits"
        print(jobs, "18 edited/clean pairs, verified function hits", hits)
