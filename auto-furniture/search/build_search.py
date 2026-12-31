"""Build the search's test program and the run_problem test tool with Zig.

Usage: python -B search/build_search.py --zig <zig> [--test]
"""
import argparse
from pathlib import Path
import subprocess

SOURCE = Path(__file__).resolve().parent
BUILD = SOURCE.parent / "build"

# Static, so the programs run without extra DLLs. Only this folder is an include path:
# the folder above holds a VERSION file that would hide the C++ header <version>.
FLAGS = ["-target", "x86_64-windows-gnu", "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror",
         "-static", "-I", str(SOURCE)]
SHARED = ["goal.cc", "placements.cc", "problem.cc", "quick.cc"]
PROGRAMS = ["test_search", "run_problem"]


def build(zig, name):
    """Compile one program unless it is newer than everything it is made from."""
    target = BUILD / f"{name}.exe"
    inputs = [*SOURCE.glob("*.cc"), *SOURCE.glob("*.h"), SOURCE.parent / "rules.h", Path(__file__)]
    if target.is_file() and target.stat().st_mtime > max(path.stat().st_mtime for path in inputs):
        return
    print(f"Building {target.name}", flush=True)
    subprocess.run([zig, "c++", *FLAGS, *[str(SOURCE / file) for file in [f"{name}.cc", *SHARED]],
                    "-o", str(target)], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--zig", required=True, help="path to zig.exe")
    parser.add_argument("--test", action="store_true", help="run the tests after building")
    args = parser.parse_args()
    BUILD.mkdir(exist_ok=True)
    # One at a time: two Zig C++ builds at once have hung on Windows.
    for name in PROGRAMS:
        build(args.zig, name)
    if args.test:
        subprocess.run([str(BUILD / "test_search.exe")], check=True)


if __name__ == "__main__":
    main()
