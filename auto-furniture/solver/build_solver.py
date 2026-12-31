"""Build AutoFurnitureSolver.exe and its tests with Visual Studio and OR-Tools.

Usage: python -B solver/build_solver.py [--test]
"""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import urllib.request
import zipfile

SOURCE = Path(__file__).resolve().parent
BUILD = SOURCE.parent / "build"
OUT = BUILD / "solver"

VERSION = "9.15"
PACKAGE = f"or-tools_x64_VisualStudio2022_cpp_v{VERSION}.6755"
URL = f"https://github.com/google/or-tools/releases/download/v{VERSION}/{PACKAGE}.zip"
SHA256 = "43429c741641c8b495ee77e44ea00f0f4524519495fd2edaf929003aa2b2ea30"

# /external:W0 keeps warnings-as-errors for our own code only.
FLAGS = ["/nologo", "/std:c++20", "/O2", "/EHsc", "/MD", "/bigobj", "/W3", "/WX", "/MP",
         "/external:W0", "/DNOMINMAX", "/DOR_PROTO_DLL=__declspec(dllimport)",
         "/DPROTOBUF_USE_DLLS", "/DABSL_CONSUME_DLL"]
LIBRARIES = ["ortools.lib", "libprotobuf.lib", "abseil_dll.lib"]
ORTOOLS_DLLS = ["ortools", "libprotobuf", "re2", "highs", "libscip", "abseil_dll", "zlib1",
                "bz2", "libutf8_validity"]
RUNTIME_DLLS = ["msvcp140", "vcruntime140", "vcruntime140_1"]


def wanted(name):
    """Whether the build needs this file, named from below the archive's top folder."""
    return (name.startswith(("include/", "lib/", "share/doc/", "share/licenses/")) or
            (name.startswith("bin/") and name.endswith(".dll")))


def ortools():
    """Return the unpacked OR-Tools folder, downloading and checking the package if needed."""
    folder = BUILD / "ortools"
    # Short on purpose: Windows stops at 260 characters and the headers nest deeply.
    unpacked = folder / VERSION
    if unpacked.is_dir():
        return unpacked
    archive = folder / f"{PACKAGE}.zip"
    folder.mkdir(parents=True, exist_ok=True)
    if not archive.is_file():
        print(f"Downloading {URL}", flush=True)
        partial = archive.with_suffix(".part")
        urllib.request.urlretrieve(URL, partial)
        partial.replace(archive)
    with archive.open("rb") as stream:
        digest = hashlib.file_digest(stream, "sha256").hexdigest()
    if digest != SHA256:
        sys.exit(f"{archive} has SHA-256 {digest}, expected {SHA256}. Delete it and run again.")
    # Unpack beside the final name, so an interrupted run is never taken as complete.
    staging = folder / "new"
    shutil.rmtree(staging, ignore_errors=True)
    with zipfile.ZipFile(archive) as package:
        for entry in package.infolist():
            # Dropping the archive's long top folder keeps the paths short.
            name = entry.filename.removeprefix(f"{PACKAGE}/")
            if not entry.is_dir() and wanted(name):
                entry.filename = name
                package.extract(entry, staging)
    staging.replace(unpacked)
    return unpacked


def visual_studio():
    """Return the environment that vcvars64.bat sets up in the newest Visual Studio."""
    vswhere = (Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio" /
               "Installer" / "vswhere.exe")
    if not vswhere.is_file():
        sys.exit("Visual Studio with the C++ tools is required (vswhere.exe not found).")
    install = subprocess.check_output(
        [str(vswhere), "-latest", "-products", "*", "-requires",
         "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath",
         "-utf8"], encoding="utf-8").strip()
    if not install:
        sys.exit("Visual Studio with the C++ tools is required.")
    vcvars = Path(install) / "VC" / "Auxiliary" / "Build" / "vcvars64.bat"
    # /u makes "set" write UTF-16, which keeps non-English folder names intact.
    # vcvars runs vswhere itself and expects to find it on PATH.
    path = os.pathsep.join([os.environ["PATH"], str(vswhere.parent)])
    listing = subprocess.check_output(f'cmd.exe /u /s /c ""{vcvars}" >nul && set"',
                                      env={**os.environ, "PATH": path}).decode("utf-16-le")
    return dict(line.split("=", 1) for line in listing.splitlines() if "=" in line[1:])


def build():
    package = ortools()
    env = visual_studio()
    # Windows variable names ignore case, but this dictionary does not.
    upper = {name.upper(): value for name, value in env.items()}
    compiler = shutil.which("cl.exe", path=upper["PATH"])
    if not compiler:
        sys.exit("cl.exe not found after vcvars64.bat.")
    objects = OUT / "obj"
    shutil.rmtree(objects, ignore_errors=True)
    objects.mkdir(parents=True)

    def cl(*arguments):
        subprocess.run([compiler, *arguments], cwd=objects, env=env, check=True)

    sources = sorted(SOURCE.glob("*.cc"))
    cl(*FLAGS, "/c", f"/external:I{package / 'include'}", *map(str, sources))
    mains = {"main": "AutoFurnitureSolver.exe", "test_solver": "test_solver.exe"}
    shared = [f"{source.stem}.obj" for source in sources if source.stem not in mains]
    for stem, program in mains.items():
        cl("/nologo", "/MD", f"{stem}.obj", *shared, f"/Fe{OUT / program}", "/link",
           f"/LIBPATH:{package / 'lib'}", *LIBRARIES)

    for name in ORTOOLS_DLLS:
        shutil.copy2(package / "bin" / f"{name}.dll", OUT)
    crt = next(Path(upper["VCTOOLSREDISTDIR"]).glob("x64/Microsoft.VC*.CRT"))
    for name in RUNTIME_DLLS:
        shutil.copy2(crt / f"{name}.dll", OUT)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--test", action="store_true", help="run the solver tests after building")
    arguments = parser.parse_args()
    try:
        build()
    except subprocess.CalledProcessError as failure:
        sys.exit(f"Build failed (exit {failure.returncode}).")
    if arguments.test:
        sys.exit(subprocess.run([str(OUT / "test_solver.exe")]).returncode)


if __name__ == "__main__":
    main()
