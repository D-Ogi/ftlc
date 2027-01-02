"""Build the native and COFF variants with a Windows x64 FTLC bootstrap."""
from argparse import ArgumentParser
import os
from pathlib import Path
import subprocess

parser = ArgumentParser(description=__doc__)
parser.add_argument("bootstrap", type=Path, help="ordinary Windows FTLC executable")
parser.add_argument("output", type=Path, help="directory for tools, generated sources and binaries")
parser.add_argument("--jobs", type=int, default=4, help="threads per compiler invocation (1 to 256, default 4)")
mode = parser.add_mutually_exclusive_group()
mode.add_argument("--logic", action="store_true", help="build only the standalone Win64 logic checker")
mode.add_argument("--logic-compiler", action="store_true", help="build the Win64 object compiler with logic checks")
mode.add_argument("--win64-only", action="store_true", help="build only the ordinary Win64 COFF compiler")
parser.add_argument("--plan", action="store_true", help="print build commands without writing files")
args = parser.parse_args()
if not 1 <= args.jobs <= 256:
    parser.error("--jobs must be between 1 and 256")
compiler = args.bootstrap.resolve(strict=True)
out = args.output.resolve()
repo = Path(__file__).resolve().parent
names = ("ftlc", "ftlc-win64")
if args.win64_only:
    names = ("ftlc-win64",)
elif args.logic:
    names = ("ftlc-logic",)
elif args.logic_compiler:
    names = ("ftlc-win64-logic",)
if compiler in (out / (name + ".exe") for name in names):
    parser.error("keep the bootstrap executable outside the output directory")
if not args.plan:
    out.mkdir(parents=True, exist_ok=True)
env = dict(os.environ, TEMP=str(out), TMP=str(out), TMPDIR=out.as_posix())


def run(*cmd):
    if args.plan:
        print(subprocess.list2cmdline(cmd))
        return
    subprocess.run(cmd, check=True, env=env, cwd=repo)


base = [compiler, "-std=c++23", "-O2", f"-j{args.jobs}", "--cache=off"]
embed = out / "mkembed.exe"
run(*base, "src/tools/mkembed.cpp", "-o", embed)
for name in names:
    # Both logic tools use the same Win64 runtime image.
    runtime = "ftlc-logic" if args.logic_compiler else name
    gen = out / ("gen-" + runtime)
    image = out / ("mkimage-" + runtime + ".exe")
    binary = out / (name + ".exe")
    flags = ["-DFTL_ARCH_X64", "-DFTL_OS_WINDOWS", "-Isrc", "-I" + gen.as_posix()]
    if name != "ftlc":
        flags.append("-DFTL_ABI_WIN64=1")
    run(embed, "src", gen, "x64-windows")
    run(*base, *flags, "src/tools/mkimage.cpp", "-o", image)
    run(image, gen / "libimage.bin", gen / "libimage_embed.cpp")
    if args.logic or args.logic_compiler:
        flags.extend(["-DFTLC_PLUGINS", "-Iplugins/logic"])
    if args.logic:
        flags.append("-DFTLC_CHECK_ONLY")
    run(*base, *flags, "src/unity.cpp", "-o", binary)
    run(binary, "--version")
