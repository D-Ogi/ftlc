# Windows x64 COFF objects and DLLs

The ordinary Windows build targets FTLC's whole-program runtime. The Win64 build
uses the Windows x64 calling convention and LLP64 types for native objects.
Choose the build before compiling a translation unit. Changing a container
format alone cannot change argument registers or the size of long.

## Build on Windows

For driver development with an existing bootstrap, run
`python build-windows.py --win64-only ..\bootstrap\ftlc.exe ..\coff`.
This skips the whole-program compiler. Use a separate output directory
because the command leaves any existing `ftlc.exe` unchanged.

The Windows build uses four compiler threads by default. Set `--jobs N`
to pass `-jN` to each bootstrap compiler invocation, including the helper
builds. Choose a value from 1 to 256. For example, on a machine with
16 available cores, try `--win64-only --jobs 16`. Use `--plan` to check
the commands without building.

For a full bootstrap, run these commands from the source root in PowerShell with Python 3 and a
working Windows x64 FTLC 0.5.11 bootstrap. Choose a separate output directory.
The first command produces both variants. The second rebuilds them using the
new ordinary compiler.

```powershell
python build-windows.py ..\bootstrap\ftlc.exe ..\stage1
python build-windows.py ..\stage1\ftlc.exe ..\stage2
..\stage2\ftlc-win64.exe --version
```

- `ftlc.exe` builds whole programs. Its normal `-c` output is an FTLC translation unit.
- `ftlc-win64.exe` uses `FTL_ABI_WIN64=1` for the library image and the compiler.
  Use `--coff` or `-c` to emit AMD64 COFF objects. It identifies itself as
  Win64 COFF and reports `x86_64-pc-windows-msvc` for `-dumpmachine`.
  The Win64 ABI uses the 8-byte double format for `long double`.
  The compiler rejects `-fx87-long-double` for this ABI.
  Link these objects externally. The object build rejects whole-program linking.

For block-scope extern declarations, run
`python tests/windows-block-extern.py ..\stage2\ftlc-win64.exe` with
clang-cl and llvm-nm on PATH. The test compares symbol names in the two
object files. It includes nested linkage specifications and deferred bodies.

Local classes use a translation-unit ordinal in object-local symbols.
Run `python tests/windows-local-names.py ..\stage2\ftlc-win64.exe` to
compare repeated objects and link three different local destructors with
the same class name across two source files.

## Experimental C++ exceptions between FTLC objects

To pass exceptions between separately compiled C++ files, use
`ftlc-win64.exe -c --coff-exceptions` on **all** the C++ files, then
link them into one executable or DLL. Rebuild all objects when the compiler
or this option changes. The default mode still analyzes one input at a time.

The option uses a private calling convention for exceptions. A single
thread-local state is shared by the objects in the image. The object that
creates the exception supplies a callback to match its types and destroy
the value. The linker resolves external type tags by name. Calls without
a visible body can now require a check and a cleanup path. This can
increase code size, especially for code with many indirect calls.

Keep exceptions inside the image. They cannot cross C entry points, DLL
boundaries, or code that uses native Microsoft C++ exceptions. A native
throwing operator new can still terminate the process on allocation failure.
Use a provider built with the same FTLC option for tests of that path.
The test includes a replacement scalar operator new. It checks that a
new handler registered in another object is called once and can clear
itself. There is one shared handler per image. The test does not replace
any operators in the compiler or the Windows runtime.
The option does not implement Windows exception unwinding. It is not a
complete C++ ABI. Do not rely on arbitrary pointer conversions, types
local to inline functions, or recovery after the runtime runs out of
storage for the exception itself. The runtime aborts in that last case.

Run `python tests/windows-exceptions.py ..\stage2\ftlc-win64.exe` with
clang-cl and lld-link on PATH. The test compiles three objects separately,
links them in both orders and checks the handlers and destructor counts
at two optimization levels.

## Optional x64 SDK calls

Some Windows headers expect the compiler to inline SDK functions. The
Win64 object compiler can instead call functions in a separate object.
Compile it once if the link needs those functions. Keep it out of builds
that already provide them.

```powershell
..\stage2\ftlc-win64.exe -O3 -D_WIN64 -D_M_X64=100 -c src/os/windows/sdk_compat.c -o sdk_compat.obj
python tests/windows-sdk-compat.py ..\stage2\ftlc-win64.exe
```

This object implements 32-bit exchange, exchange-add, increment and
decrement, 32-bit and 64-bit AND and OR, and compare-exchange for 32-bit
integers, 64-bit integers and pointers. Increment and decrement return
the new value. The other operations return the old value. All use
sequential consistency. It also provides the x64 GS read and the C++ library
helper `__roundf`. Link the C runtime for `roundf`. Use the same CRT choice
for the whole application. The test needs clang-cl, lld-link and llvm-nm.
It checks the external references in the caller, return values, rounding,
the current thread pointer and counters shared by eight threads at two
optimization levels. This is a functional test. Out-of-line calls add
overhead compared with native intrinsics.

For 64-bit exchange, pointer exchange or byte stores, build the separate
memory object. It has no math or thread environment dependency. Add only
the objects that supply missing calls.

```powershell
..\stage2\ftlc-win64.exe -O3 -D_WIN64 -D_M_X64=100 -c src/os/windows/sdk_memory.c -o sdk_memory.obj
python tests/windows-sdk-memory.py ..\stage2\ftlc-win64.exe
```

`_InterlockedExchange64` and `_InterlockedExchangePointer` return the old
value and use sequentially consistent exchange. `__stosb` uses volatile
byte stores. The test checks each exchanged value across six threads and
compares byte fills with the C runtime, including bytes outside the range.

## Link a C DLL

Use a shell with `lld-link` on PATH. This leaf function needs no CRT startup,
global initialization or DLL entry point.

```powershell
'long add(long x, long y) { return x + y; }' | Set-Content -Encoding ascii add.c
..\stage2\ftlc-win64.exe --coff -O2 add.c -o add.obj
lld-link /dll /noentry /nodefaultlib /export:add add.obj /out:add.dll
python -c "import ctypes; f = ctypes.CDLL('./add.dll').add; assert f(20, 22) == 42"
```

For normal libraries select the correct CRT, entry point and exports for the
project. Do not copy the no-entry options to a library that needs initialization.
FTLC does not implement `-shared`. For separate objects on Windows use one
compiler invocation per input. Multiple inputs with an explicit `-o file.obj`
produce one combined object.

## Verify the build

Use a Windows x64 developer shell with clang-cl, lld-link and the MSVC libraries.

```powershell
python tests/windows-coff.py ..\stage2\ftlc-win64.exe ..\stage2\ftlc.exe
python tests/windows-optimizations.py ..\stage2\ftlc-win64.exe ..\stage2\ftlc.exe
python tests/windows-ffi/check.py ..\stage2\ftlc.exe
pwsh -NoProfile -File tests/windows-rsp.ps1 -Compiler ..\stage2\ftlc.exe
```

The COFF test links separate and combined objects into a DLL, checks a Clang
caller at two optimization levels, links a C++ namespace function, and checks
object reuse and rejected combinations. It covers a subset of the ABI.
Windows SDK headers, inline assembly, C++ exceptions and unwind information
need separate validation for each application.

The optimizer test runs a generated bidirectional sequence across the
signed and unsigned 32-bit boundaries with both compilers. It runs the
list and coroutine tests with the whole-program compiler. For these
tests, the Win64 object compiler checks compilation only. Linking a
coroutine requires the corresponding runtime.

## Mixing C and C++ headers on Win64

When a C++ source uses both UCRT `<stddef.h>` and the compiler's
`<cstddef>`, pass `-D_CRT_USE_BUILTIN_OFFSETOF=1`. Both headers then
define `offsetof` with the same builtin. Keep `-Werror` on and use
`-isystem` for the SDK include directories only.

## Windows SDK headers for C

The Win64 compiler accepts a subset of the MSVC and Windows SDK headers.
Pass `-Iinclude/win64-sdk` before the SDK directories to opt in. Keep this
directory off the include path of other compilers and the ordinary FTLC
build. It supplies x64 intrinsic adapters and maps the C `isnan` macro to
the compiler builtin. It does not supply the SDK or a complete intrinsics
library.

Run the integration test in the same shell as the COFF test. Set the
environment variables to the installed developer kit paths.

```powershell
$inc = Join-Path $env:WindowsSdkDir "Include\$env:WindowsSDKVersion"
$ms = Join-Path $env:VCToolsInstallDir "include"
python tests/windows-sdk.py ..\stage2\ftlc-win64.exe -I "$inc\um" -I "$inc\shared" -I $ms -I "$inc\ucrt"
```

The test calls a C object from Clang at two optimization levels. It checks
wide tokens, variable arguments, 64-bit literals, selectany data, bit scans
and NaN handling. It checks C and C++ language macros separately. A declaration
of thread-local data checks parsing only.

Run `python tests/windows-lookup.py ..\stage2\ftlc-win64.exe` with clang-cl
and lld-link on PATH. It uses synthetic C++ declarations with `-nostdinc++`.
It checks global and standard-library overloads in both declaration orders
and calls the resulting objects from a separate Clang C++ file. This covers
simple functions, a nested namespace, a variable, an enum and a struct.
It does not establish full compatibility with an external C++ library.

Run `python tests/windows-bitfields.py ..\stage2\ftlc-win64.exe` with
clang-cl and lld-link on PATH. It compares field offsets, sizes, alignment
and values exchanged in both directions for C11 and C++20. Win64 bit-fields
occupy whole units of the declared storage size. Packing can reduce the unit
alignment. If a C++ class needs a new layout after a member type becomes
complete, the compiler rejects unnamed bit-fields in that class. It does
not retain enough information to recompute their storage units.

Run `python tests/windows-cpu.py ..\stage2\ftlc-win64.exe` with llvm-objdump,
clang-cl and lld-link on PATH. The test compares CPU queries on one logical
processor, checks register preservation, and inspects the cache instructions.
Callers must check CPU support before using CLFLUSH and CLFLUSHOPT. The test
reports which instructions it could execute. The SDK adapter uses MFENCE for
`__faststorefence`. Include <intrin.h> for the two-argument `__cpuid`. The
GNU macro in <cpuid.h> takes five arguments and has priority when defined.

The Win64 COFF test also checks C++ declarations of C runtime functions
with 64-bit counts. It links two unreferenced C-linkage selectany constants
from C++ with a separate C reader. Other C++ templates, overloads and
class ABIs require separate tests before using a library across compilers.

## Narrow output streams in Win64 objects

Compile `src/os/windows/sdk_streams.cpp` once with the same Win64 FTLC
compiler and exception options as the application. Link its object first,
before objects that write to standard streams in global constructors.
The CRT runs these constructors in link order. The provider belongs to
one executable or DLL. Do not pass C++ stream objects across this boundary
or use the MSVC C++ stream objects in its place.

The provider connects `std::cout` to standard output, and `std::cerr` and
`std::clog` to standard error. Each stream has one address in the image.
Without the provider, calls that use these streams must fail at link time.
This module does not supply standard input, wide streams or a full locale
implementation. It does not change the whole-program compiler.

Run `python tests/windows-output-streams.py ..\stage2\ftlc-win64.exe`
to check constructor output, ties, padding across objects, embedded zeros,
unique stream slots and both output channels. The test also checks the
link failure without the provider and a stream exception raised in a
different object from the one that set the mask. Link synchronization.lib
if the exception path needs the Windows address wait functions.

## Temporary storage in Win64 objects

Direct calls to `_alloca` with the Windows signature use the compiler's
allocation marks. The COFF runtime keeps a thread-local list of CRT blocks
and frees them in reverse order on normal return. A nested call restores
its own mark. The default alignment is 16 bytes.

This is a compatibility implementation. It uses the heap and can cost more
than native stack allocation. Do not rely on stack addresses, stack overflow
exceptions, or cleanup across object files with longjmp, exception unwinding,
or fiber switches. The tests cover normal C and C++ returns and nested calls
through a separately compiled caller.

## Incremental builds on the native x64 compiler

Run `python tests/shared-table-cache.py ..\stage2\ftlc.exe` to compare
cached and clean programs after data, string, pointer and offset edits.
This test also requires verified function cache hits with one and four jobs.

The early function cache normally records reachable global data in its
key. On x64, a user function that reaches a table with 1024 or more
relocations falls back to the existing code cache after optimization.
This avoids repeated table traversal for small functions. The limit
applies to each table separately. The runtime and explicit disk memo
paths retain the full traversal.
