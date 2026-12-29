"""Windows build: run both tests in WSL, build CatToFront.dll with Zig, pack the Vortex zip."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import zipfile

ROOT = Path(__file__).resolve().parent
VERSION = json.loads((ROOT / "description.json").read_text(encoding="utf-8"))["version"]
# The process test needs a Linux compiler: it replaces windows.h and the Win32 calls with fakes.
TESTS = """set -e
out=$(mktemp -d); trap 'rm -r "$out"' EXIT
cc -std=c99 -Wall -Wextra -Werror -Isrc test/test_logic.c src/front_logic.c -o "$out/logic"
"$out/logic"
cc -std=c11 -Wall -Wno-unused-function -Itest/fake_windows -Isrc test/test_process.c src/front_logic.c -o "$out/process"
"$out/process"
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--zig", type=Path, required=True, help="path to zig.exe (0.15.2)")
    parser.add_argument("--distro", default="Ubuntu", help="WSL distribution that has cc")
    args = parser.parse_args()
    if f'#define MOD_VERSION     "{VERSION}"' not in (ROOT / "src/main.c").read_text(encoding="utf-8"):
        raise SystemExit("description.json and src/main.c disagree on the version.")
    subprocess.run(["wsl.exe", "-d", args.distro, "--cd", str(ROOT), "--", "sh", "-s"],
                   input=TESTS.encode(), check=True)

    build, dist = ROOT / "build", ROOT / "dist"
    build.mkdir(exist_ok=True)
    dist.mkdir(exist_ok=True)
    dll = build / "CatToFront.dll"
    subprocess.run([str(args.zig), "cc", "-target", "x86_64-windows-gnu", "-shared", "-O2", "-s", "-std=c99",
                    "-Wall", "-Wextra", "-Werror", "-Wno-cast-function-type",
                    str(ROOT / "src/main.c"), str(ROOT / "src/front_logic.c"), "-o", str(dll)], check=True)

    files = {"CatToFront.dll": dll, "LICENSE.txt": ROOT / "LICENSE",
             "THIRD_PARTY_NOTICES.md": ROOT / "THIRD_PARTY_NOTICES.md",
             "cat_to_front.ini": ROOT / "cat_to_front.ini", "description.json": ROOT / "description.json"}
    archive = dist / f"CatToFront-{VERSION}.zip"
    with zipfile.ZipFile(archive, "w") as z:
        for name, path in files.items():
            info = zipfile.ZipInfo(f"CatToFront/{name}", date_time=(1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, path.read_bytes())
    for path in (dll, archive):
        print(hashlib.sha256(path.read_bytes()).hexdigest(), path)


if __name__ == "__main__":
    main()
