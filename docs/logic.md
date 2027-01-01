# Checking integer conditions

The optional `logic` plugin checks pairs of comparisons in C and C++ function
bodies. Both tools below run the same check on the typed tree after a
successful parse, before lowering. Source annotations are unnecessary.

## Windows x64

Run these commands from the repository root with a native Windows FTLC
bootstrap. Use an output directory separate from the bootstrap. Add
`--plan` to print the build commands without writing files.

```powershell
python -B build-windows.py --logic path/to/ftlc.exe out
python -B build-windows.py --logic-compiler path/to/ftlc.exe out
out/ftlc-logic.exe --plugins
out/ftlc-logic.exe -I include -DDEBUG=1 a.c b.cpp
out/ftlc-win64-logic.exe --cache=off -c a.c -o a.obj
python -B tests/logic.py out/ftlc-logic.exe out/ftlc-win64-logic.exe
```

The first build produces the standalone syntax checker. The second produces
the Win64 COFF object compiler with the plugin enabled. The ordinary build
keeps its existing defaults. Build the two variants sequentially because they
share generated runtime files. The compiler runs checks on actual parses.
Use the standalone tool or disable the compiler cache for repeatable diagnostics.
Tests accept the checker alone if the compiler is unavailable.

## Diagnostics

| Rule | Example |
| --- | --- |
| `[logic-contradiction]` | `n == 1 && n == 2` |
| `[logic-tautology]` | `n < 4 || n >= 4` |
| `[logic-shadowed]` | `if (n < 5) ... else if (n < 2) ...` |

Use `-Werror=plugin-logic` to fail on these warnings or
`-Wno-plugin-logic` to silence them. FTLC's own `-Wduplicated-cond` handles
identical tests when enabled. Other compiler diagnostics can still appear.
`--diagnostics-format=json` writes source diagnostics as JSON lines on
standard error. Filter by `flag == "-Wplugin-logic"`. Driver usage errors
are text.

The checker accepts a subset of compiler flags. See `--help`.
Use `-x c` or `-xc++` for unusual file names and `-x none` to return to
extension detection. Supply the original include paths, forced includes,
language version and definitions. Response files use FTLC's `@file` syntax.
Each input runs in its own process for multi-file checks. Normal source
errors allow later inputs to run. The checker returns the largest exit
status. Warnings alone return 0, compilation errors return 1, and invalid
options return 2. Invalid command lines can stop the whole invocation.

## Scope

The check looks for direct comparisons of one variable against integer
constants in the same integer type, up to 64 bits. It accepts either operand
order. It checks the domain minimum, both comparison boundaries and each
representable successor. These points cover every interval on which the
two results are constant. Signed values use an order-preserving sign-bit
flip.

Only immediate pairs in `&&`, `||` and adjacent `if` / `else if` branches
are considered. The check skips volatile or atomic values, calls, indirect
loads, explicit conversions that remain in the tree, system headers and
template instantiations. It does not infer general control flow or track
assignments. A failed parse, deferred body or expression already folded by
the front end can leave code unchecked. Review compiler errors separately
before interpreting a run with zero warnings.
