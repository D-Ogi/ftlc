"""Build the native and COFF variants with a Windows x64 FTLC bootstrap."""
from argparse import ArgumentParser
import os
from pathlib import Path
import subprocess

parser = ArgumentParser(description=__doc__)
parser.add_argument("bootstrap", type=Path, help="ordinary Windows FTLC executable")
parser.add_argument("output", type=Path, help="directory for tools, generated sources and binaries")
args = parser.parse_args()
compiler = args.bootstrap.resolve(strict=True)
out = args.output.resolve()
repo = Path(__file__).resolve().parent
if compiler in (out / "ftlc.exe", out / "ftlc-win64.exe"):
    parser.error("keep the bootstrap executable outside the output directory")
out.mkdir(parents=True, exist_ok=True)
env = dict(os.environ, TEMP=str(out), TMP=str(out), TMPDIR=out.as_posix())


def run(*cmd):
    subprocess.run(cmd, check=True, env=env, cwd=repo)


base = [compiler, "-std=c++23", "-O2", "-j4", "--cache=off"]
embed = out / "mkembed.exe"
run(*base, "src/tools/mkembed.cpp", "-o", embed)
for name in ("ftlc", "ftlc-win64"):
    gen = out / ("gen-" + name)
    image = out / ("mkimage-" + name + ".exe")
    binary = out / (name + ".exe")
    flags = ["-DFTL_ARCH_X64", "-DFTL_OS_WINDOWS", "-Isrc", "-I" + gen.as_posix()]
    if name == "ftlc-win64":
        flags.append("-DFTL_ABI_WIN64=1")
    run(embed, "src", gen, "x64-windows")
    run(*base, *flags, "src/tools/mkimage.cpp", "-o", image)
    run(image, gen / "libimage.bin", gen / "libimage_embed.cpp")
    run(*base, *flags, "src/unity.cpp", "-o", binary)
    run(binary, "--version")
