"""Test the recovery launcher without starting Mewgenics or touching real installs."""
import argparse
import ctypes
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile
import time
import unittest

from build import EXPECTED, ROOT


class LauncherChecks(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="auto-furniture-launch-")
        self.addCleanup(self.temp.cleanup)
        self.game = Path(self.temp.name) / "Steam library ñ & 100%" / "Mewgenics"
        self.mods = self.game / "mods"
        self.assets = self.mods / "AutoFurniture"
        shutil.copytree(ROOT / "build/data-mod", self.assets)
        self.launcher = self.assets / "Launch Auto Furniture.exe"
        shutil.copy2(ROOT / "build/Launch Auto Furniture.exe", self.launcher)
        shutil.copy2(ROOT / "build/AutoFurniture.dll", self.mods / "AutoFurniture.dll")
        shutil.copy2(GAME_EXE, self.game / "Mewgenics.exe")
        # Existence fixture only: no real loader or game is executed here.
        (self.game / "version.dll").write_bytes(b"loader presence fixture")

    def check(self, expected=0):
        result = subprocess.run([str(self.launcher), "--check"], capture_output=True,
                                encoding="utf-8", timeout=10, cwd=self.temp.name)
        self.assertEqual(result.returncode, expected, result.stderr)
        return result.stdout.strip() if not expected else result.stderr.strip()

    def arguments(self, command):
        count = ctypes.c_int()
        split = ctypes.windll.shell32.CommandLineToArgvW
        split.argtypes = [ctypes.c_wchar_p, ctypes.POINTER(ctypes.c_int)]
        split.restype = ctypes.POINTER(ctypes.c_wchar_p)
        values = split(command, ctypes.byref(count))
        try:
            return [values[i] for i in range(count.value)]
        finally:
            ctypes.windll.kernel32.LocalFree.argtypes = [ctypes.c_void_p]
            ctypes.windll.kernel32.LocalFree(values)

    def test_plain_launch_recovered_and_files_unchanged(self):
        before = {p: hashlib.sha256(p.read_bytes()).digest() for p in self.game.rglob("*") if p.is_file()}
        command = self.check()
        self.assertEqual(self.arguments(command), [str(self.game / "Mewgenics.exe"), "-modpaths", str(self.assets)])
        dll = ctypes.CDLL(str(ROOT / "build/AutoFurniture.dll"))
        gate = dll.AutoFurnitureValidateAssetsW
        gate.argtypes = [ctypes.c_wchar_p, ctypes.c_wchar_p]
        self.assertEqual(gate(str(self.mods / "AutoFurniture.dll"), "Mewgenics.exe"), 0)
        self.assertEqual(gate(str(self.mods / "AutoFurniture.dll"), command), 1)
        self.assertEqual(before, {p: hashlib.sha256(p.read_bytes()).digest() for p in self.game.rglob("*") if p.is_file()})

    def test_enabled_order_bom_spaces_and_unicode(self):
        names = ["First ñ & literal %PATH%", "AutoFurniture", "Last mod"]
        for name in names:
            (self.mods / name).mkdir(exist_ok=True)
        (self.mods / "modlist.txt").write_bytes(("\ufeff" + "\r\n".join(names) + "\r\n").encode("utf-8"))
        self.assertEqual(self.arguments(self.check()), [str(self.game / "Mewgenics.exe"), "-modpaths", *[str(self.mods / n) for n in names]])

    def test_invalid_or_disabled_lists_fail_closed(self):
        for listing in ("", "AutoFurniture\nAutoFurniture", "..\nAutoFurniture", "C:/Elsewhere\nAutoFurniture",
                        "Missing\nAutoFurniture", "AutoFurniture\x00", 'Bad"name\nAutoFurniture'):
            with self.subTest(listing=listing):
                (self.mods / "modlist.txt").write_text(listing, encoding="utf-8")
                self.check(1)
        (self.mods / "modlist.txt").write_bytes(b"\xff\xfeX\x00")
        self.check(1)
        (self.mods / "modlist.txt").unlink()
        (self.mods / "Another mod").mkdir()
        self.assertIn("Other mod folders", self.check(1))

    def test_game_dll_and_asset_checks_are_enforced(self):
        for path in (self.game / "Mewgenics.exe", self.mods / "AutoFurniture.dll",
                     self.assets / "swfs/auto_furniture.swf", self.assets / "swfs/swflist.gon.append"):
            original = path.read_bytes()
            with self.subTest(path=path.name):
                path.write_bytes(original + b"mismatch")
                self.check(1)
                path.unlink()
                self.check(1)
                path.write_bytes(original)
        self.check()

    def test_loader_configuration_is_respected(self):
        ini = self.game / "chainloader.ini"
        for config in ("Enabled=0", "ScanPath=elsewhere", "MewtatorManifest=C:/mods/manifest.txt"):
            ini.write_text("[Chainloader]\n" + config, encoding="utf-8")
            self.check(1)
        ini.write_text("[Chainloader]\nEnabled=1\nScanPath=mods\nMewtatorManifest=\n", encoding="utf-8")
        self.check()
        (self.game / "version.dll").unlink()
        self.check(1)

    def test_create_process_preserves_arguments_and_working_directory(self):
        output = Path(self.temp.name) / "record.bin"
        subprocess.run([str(ROOT / "build/test_launcher.exe"), "--spawn", str(self.game), str(output)], check=True, timeout=10)
        deadline = time.monotonic() + 5
        while not output.exists() and time.monotonic() < deadline:
            time.sleep(0.02)
        self.assertTrue(output.exists())
        # Child writes only this temporary file, then closes it.
        data = []
        for _ in range(100):
            try:
                data = output.read_bytes().decode("utf-16-le").split("\0")
                if data[-1:] == [""] and len(data) == 4:
                    break
            except PermissionError:
                pass
            time.sleep(0.02)
        self.assertEqual(data, [str(self.game), "space and ñ & literal %PATH%", "-modpaths", ""])

    def test_existing_process_is_detected(self):
        # This is our harmless recorder, not the game executable copied above.
        helper = Path(self.temp.name) / "Mewgenics.exe"
        shutil.copy2(ROOT / "build/test_launcher.exe", helper)
        ready = Path(self.temp.name) / "ready"
        process = subprocess.Popen([str(helper), "--hold", str(ready)])
        try:
            deadline = time.monotonic() + 5
            while not ready.exists() and time.monotonic() < deadline:
                time.sleep(0.02)
            self.assertTrue(ready.exists())
            subprocess.run([str(ROOT / "build/test_launcher.exe"), "--running", "fixture"], check=True, timeout=5)
        finally:
            ready.unlink(missing_ok=True)
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.terminate()
                process.wait(timeout=5)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path)
    args = parser.parse_args()
    GAME_EXE = args.exe.resolve()
    if hashlib.sha256(GAME_EXE.read_bytes()).hexdigest() != EXPECTED:
        raise SystemExit("Use the supported executable as a read-only fixture.")
    unittest.main(argv=[__file__])
