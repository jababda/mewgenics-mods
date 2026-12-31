"""Build exact-version guarded release and disposable-test DLLs."""
import argparse
import hashlib
from pathlib import Path
import struct
import subprocess
import assets

EXPECTED = "4127cd6a792ae528bca6f65a8873dd61789591937d87656c2b586a5e30eb77ea"
ROOT = Path(__file__).resolve().parent
VERSION = (ROOT / "VERSION").read_text(encoding="ascii").strip()
TARGET = ["-target", "x86_64-windows-gnu"]
WARNINGS = ["-Wall", "-Wextra", "-Werror"]
# The search sources the mod needs. problem.cc only reads the text form the tests use.
SEARCH_SOURCES = ("goal", "placements", "quick", "search_api")
# Libraries that come with Windows. The DLL must need nothing else.
WINDOWS_DLLS = ("kernel32.dll", "user32.dll", "shell32.dll", "bcrypt.dll")


def rva_offset(data, rva, size):
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    sections, optional_size = struct.unpack_from("<H12xH", data, pe + 6)
    table = pe + 24 + optional_size
    for index in range(sections):
        _, address, raw_size, raw_offset = struct.unpack_from("<IIII", data, table + index * 40 + 8)
        if address <= rva and rva + size <= address + raw_size:
            return raw_offset + rva - address
    raise ValueError(f"RVA {rva:x} is outside the image")


def rva_bytes(data, rva, size=64):
    offset = rva_offset(data, rva, size)
    return data[offset:offset + size]


def imported_dlls(data):
    """Names of the libraries a 64-bit DLL or program loads."""
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    # The import table's address is the second data directory of the optional header.
    table = struct.unpack_from("<I", data, pe + 24 + 112 + 8)[0]
    names = []
    while True:
        name = struct.unpack_from("<I", data, rva_offset(data, table + len(names) * 20, 20) + 12)[0]
        if not name:
            return names
        start = rva_offset(data, name, 1)
        names.append(data[start:data.index(0, start)].decode("ascii"))


def check_imports(path):
    foreign = [name for name in imported_dlls(path.read_bytes())
               if name.lower() not in WINDOWS_DLLS and not name.lower().startswith("api-ms-win-crt-")]
    if foreign:
        raise SystemExit(f"{path.name} needs libraries that do not come with Windows: {', '.join(foreign)}")


def build_dlls(zig, out):
    """The mod is C and its search is C++: compile each on its own, then link with the C++ library."""
    search = []
    for name in SEARCH_SOURCES:
        search.append(str(out / f"{name}.o"))
        # Only search/ is an include folder: the VERSION file above it would hide the header <version>.
        subprocess.run([zig, "c++", *TARGET, "-std=c++20", "-O2", *WARNINGS, "-I" + str(ROOT / "search"),
                        "-c", str(ROOT / "search" / f"{name}.cc"), "-o", search[-1]], check=True)
    for name, flags in [("AutoFurnitureProbe", []), ("AutoFurniture", ["-DAF_RELEASE"])]:
        mod = str(out / f"{name}.o")
        subprocess.run([zig, "cc", *TARGET, "-O2", *flags, *WARNINGS, "-I" + str(out),
                        "-c", str(ROOT / "native.c"), "-o", mod], check=True)
        dll = out / f"{name}.dll"
        # -O2 here too: it decides how the C++ library that gets linked in is built.
        subprocess.run([zig, "c++", *TARGET, "-shared", "-O2", "-s", mod, *search, "-o", str(dll),
                        "-lbcrypt", "-luser32", "-lshell32"], check=True)
        check_imports(dll)
        print(dll)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--zig", type=Path, required=True)
    args = parser.parse_args()
    data = args.exe.read_bytes()
    if hashlib.sha256(data).hexdigest() != EXPECTED:
        raise SystemExit("Unsupported executable. No DLL built.")
    out = ROOT / "build"
    out.mkdir(exist_ok=True)
    assets.build()
    arrays = {"EXPECTED_SHA256": bytes.fromhex(EXPECTED),
              "EXPECTED_UI_SHA256": hashlib.sha256((out / "data-mod/swfs/auto_furniture.swf").read_bytes()).digest(),
              "EXPECTED_APPEND_SHA256": hashlib.sha256((out / "data-mod/swfs/swflist.gon.append").read_bytes()).digest(),
              "UPDATE_BYTES": rva_bytes(data, 0x1A5AB0),
              "INPUT_BYTES": rva_bytes(data, 0xC36110),
              "HIT_BYTES": rva_bytes(data, 0x97F0E0),
              "HOVER_BYTES": rva_bytes(data, 0x1A0880)}
    (out / "guard.h").write_text("\n".join(
        f"static const unsigned char {name}[]={{" + ",".join(map(str, value)) + "};"
        for name, value in arrays.items()) + f'\n#define AF_VERSION "{VERSION}"\n', encoding="ascii")
    build_dlls(str(args.zig), out)
    launcher_arrays = {key: arrays[key] for key in
                       ("EXPECTED_SHA256", "EXPECTED_UI_SHA256", "EXPECTED_APPEND_SHA256")}
    launcher_arrays["EXPECTED_DLL_SHA256"] = hashlib.sha256((out / "AutoFurniture.dll").read_bytes()).digest()
    (out / "launcher-guard.h").write_text("\n".join(
        f"static const unsigned char {name}[]={{" + ",".join(map(str, value)) + "};"
        for name, value in launcher_arrays.items()), encoding="ascii")
    for source, output in [("launcher.c", "Launch Auto Furniture.exe"), ("test_launcher.c", "test_launcher.exe")]:
        subprocess.run([str(args.zig), "cc", "-target", "x86_64-windows-gnu", "-O2", "-municode", "-UNDEBUG",
                        "-Wall", "-Wextra", "-Werror", "-I" + str(out), str(ROOT / source),
                        "-o", str(out / output), "-lbcrypt", "-luser32", "-lshell32"], check=True)
    subprocess.run([str(args.zig), "cc", "-O2", "-UNDEBUG", "-DAF_RELEASE",
                    "-Wall", "-Wextra", "-Werror", "-I" + str(out), str(ROOT / "test_ui.c"),
                    "-o", str(out / "test_ui.exe"), "-lbcrypt", "-luser32", "-lshell32"], check=True)
    subprocess.run([str(out / "test_ui.exe")], check=True)


if __name__ == "__main__":
    main()
