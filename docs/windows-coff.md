# Windows x64 COFF objects and DLLs

The ordinary Windows build targets FTLC's whole-program runtime. The Win64 build
uses the Windows x64 calling convention and LLP64 types for native objects.
Choose the build before compiling a translation unit. Changing a container
format alone cannot change argument registers or the size of long.

## Build on Windows

Run these commands from the source root in PowerShell with Python 3 and a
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
  Link these objects externally. The object build rejects whole-program linking.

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
python tests/windows-ffi/check.py ..\stage2\ftlc.exe
pwsh -NoProfile -File tests/windows-rsp.ps1 -Compiler ..\stage2\ftlc.exe
```

The COFF test links separate and combined objects into a DLL, checks a Clang
caller at two optimization levels, links a C++ namespace function, and checks
object reuse and rejected combinations. It covers a subset of the ABI.
Windows SDK headers, inline assembly, C++ exceptions and unwind information
need separate validation for each application.
