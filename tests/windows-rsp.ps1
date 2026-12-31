# Exercise the native Windows driver. Run from PowerShell with the path to ftlc.exe.
param([Parameter(Mandatory)][string]$Compiler)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$Compiler = (Resolve-Path -LiteralPath $Compiler).Path
$root = Join-Path ([IO.Path]::GetTempPath()) ("ftlc test " + [guid]::NewGuid())
$oldTemp, $oldTmp, $oldTmpDir, $oldCache = $env:TEMP, $env:TMP, $env:TMPDIR, $env:FTLC_CACHE_DIR
New-Item -ItemType Directory -Path $root | Out-Null
Push-Location -LiteralPath $root
try {
    $env:TEMP = $env:TMP = $root
    $env:TMPDIR = $root.Replace('\','/')
    $env:FTLC_CACHE_DIR = "$env:TMPDIR/cache"
    @'
#include <stdio.h>
#include <string.h>
int main(int argc, char **argv) {
    if (argc == 3) {
        if (strcmp(argv[2], "--")) return 8;
        printf("%s\n", argv[1]);
        return 0;
    }
    if (argc == 4)
        return strcmp(argv[1], "x\\y") || strcmp(argv[2], "*.c")
            || (strcmp(argv[3], "@literal") && strcmp(argv[3], "--"));
    if (argc != 2) return 7;
    printf("hello %s\n", argv[1]);
#ifdef CHANGE
#ifdef __OPTIMIZE__
    puts("optimized");
#endif
#endif
    return 0;
}
'@ | Set-Content -LiteralPath hello.c -Encoding ascii
    $output = & $Compiler run hello.c -- "two words"
    if ($LASTEXITCODE -ne 0 -or $output -ne 'hello two words') { throw 'ftlc run failed' }

    # These arguments belong to the program even when a matching file exists.
    'expanded' | Set-Content -LiteralPath literal -Encoding ascii
    'run -I . hello.c -- x\y *.c @literal' | Set-Content -LiteralPath run.rsp -Encoding ascii
    & $Compiler '@run.rsp'
    if ($LASTEXITCODE -ne 0) { throw 'Response file changed program arguments' }
    & $Compiler run hello.c 'x\y' '*.c' '--'
    if ($LASTEXITCODE -ne 0) { throw 'A literal -- changed preceding program arguments' }
    New-Item -ItemType Directory -Path folder | Out-Null
    '@loop' | Set-Content -LiteralPath loop -Encoding ascii
    foreach ($arg in '@literal', '@folder', '@loop', '@missing\path') {
        $output = & $Compiler run hello.c $arg '--'
        if ($LASTEXITCODE -ne 0 -or $output -cne $arg) { throw "Program argument changed. $arg" }
    }

    # Additional translation units before -- can come from nested response files.
    'int next(void); int main(void) { return next(); }' | Set-Content -LiteralPath one.c -Encoding ascii
    'int next(void) { return 0; }' | Set-Content -LiteralPath two.c -Encoding ascii
    'two.c' | Set-Content -LiteralPath units.rsp -Encoding ascii
    'run one.c @units.rsp --' | Set-Content -LiteralPath all.rsp -Encoding ascii
    & $Compiler '@all.rsp'
    if ($LASTEXITCODE -ne 0) { throw 'Nested translation unit missing' }
    'two.c --' | Set-Content -LiteralPath units.rsp -Encoding ascii
    'run one.c @units.rsp' | Set-Content -LiteralPath all.rsp -Encoding ascii
    & $Compiler '@all.rsp'
    if ($LASTEXITCODE -ne 0) { throw 'Nested separator missing' }

    'int main(void) { return 0; }' | Set-Content -LiteralPath ok.c -Encoding ascii
    'matched' | Set-Content -LiteralPath obj123 -Encoding ascii
    '-M -MT "obj*" ok.c' | Set-Content -LiteralPath target.rsp -Encoding ascii
    $rule = & $Compiler '@target.rsp'
    if ($LASTEXITCODE -ne 0 -or "$rule" -notmatch '^obj\*:') { throw "Dependency target changed. $rule" }

    # Nested response files, spaces, a non-ASCII component, CRLF, both
    # path separator styles, and literal quote characters in a definition.
    $src = "project $([char]0x6821)"
    New-Item -ItemType Directory -Path $src, 'SDK headers', 'bin.v1' | Out-Null
    '#define CODE 42' | Set-Content -LiteralPath 'SDK headers\value.h' -Encoding ascii
    @'
#include "local.h"
#include <value.h>
#include <stdio.h>
int main(void) { printf("%s %d\n", LABEL, CODE + LOCAL); }
'@ | Set-Content -LiteralPath "$src\main.c" -Encoding ascii
    '#define LOCAL 1' | Set-Content -LiteralPath "$src\local.h" -Encoding ascii
    $utf8 = [Text.UTF8Encoding]::new($true)
    [IO.File]::WriteAllText("$root\$src\opts.rsp", '-I"SDK headers\\" -D "LABEL=\"Palo Alto\\Test\""', $utf8)
    $argsText = '"@' + $src + '\opts.rsp"' + [Environment]::NewLine + '"' + $root + '\' + $src + '\main.c" -o bin.v1\result'
    [IO.File]::WriteAllText("$root\build.rsp", $argsText, $utf8)
    & $Compiler '@build.rsp'
    if ($LASTEXITCODE -ne 0) { throw 'Compilation using @build.rsp failed' }
    $result = & .\bin.v1\result.exe
    if ($LASTEXITCODE -ne 0 -or $result -ne 'Palo Alto\Test 43') { throw "Unexpected @-file output. $result" }

    # A drive-qualified include does not have a containing-directory prefix.
    $absolute = Join-Path $root 'SDK headers\value.h'
    @"
#include <$absolute>
#if CODE != 42
#error Wrong header
#endif
int main(void) { return 0; }
"@ | Set-Content -LiteralPath 'bin.v1\absolute.c' -Encoding ascii
    & $Compiler -c 'bin.v1\absolute.c' -o 'bin.v1\absolute.o'
    if ($LASTEXITCODE -ne 0) { throw 'Absolute Windows include failed' }
} finally {
    $ErrorActionPreference = 'Stop'
    Pop-Location
    $env:TEMP, $env:TMP, $env:TMPDIR, $env:FTLC_CACHE_DIR = $oldTemp, $oldTmp, $oldTmpDir, $oldCache
    $resolved = (Resolve-Path -LiteralPath $root).Path
    if ($resolved -eq [IO.Path]::GetFullPath($root) -and (Split-Path -Leaf $resolved) -match "^ftlc test [0-9a-f-]{36}$" -and !(Get-Item -LiteralPath $resolved).LinkType) { Remove-Item -LiteralPath $resolved -Recurse -Force }
}
