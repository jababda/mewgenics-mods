"""Run offline guards and fixture checks, plus the compiled native snapshot reader.

Pass --exe <game>/Mewgenics.exe to also measure the translations with the game's fonts.
"""
import argparse
import ctypes
import csv
import json
import re
from contextlib import closing
from pathlib import Path
import sqlite3
import struct
import shutil
import subprocess
import sys
import tempfile
import unittest
import zlib
from unittest.mock import patch

import assets
import localization
from session import MARKER_ID, ROOT, decode, fixture, loader_config, records

GAME = None  # the folder given with --exe

# The fonts the game tries for Edmundm text, by language (data/font_remap.gon in resources.gpak).
FONTS = {"ru": ("EdmundmCyr", "Edmundm"), "ko": ("TikaFont", "KoreanAll"),
         "ja": ("Edmundm", "EdmundmJP"), "zh-cn": ("Edmundm", "EdmundmCN")}
DEFAULT_FONTS = ("Edmundm", "EdmundmCyr", "EdmundmCN", "EdmundmJP", "KoreanAll")


def game_fonts(game):
    """Glyph advances, as a share of the text size, of every exported font."""
    with (game / "resources.gpak").open("rb") as stream:
        entries, files = [], {}
        for _ in range(struct.unpack("<I", stream.read(4))[0]):
            name = stream.read(struct.unpack("<H", stream.read(2))[0]).decode()
            entries.append((name, struct.unpack("<I", stream.read(4))[0]))
        for name, size in entries:
            if name in ("swfs/fonts.swf", "swfs/international_fonts.swf", "swfs/unicodefont.swf"):
                files[name] = stream.read(size)
            else:
                stream.seek(size, 1)
    fonts = {}
    for data in files.values():
        if data[:3] == b"CWS":
            data = data[:8] + zlib.decompress(data[8:])
        at = 8 + (5 + (data[8] >> 3) * 4 + 7) // 8 + 4  # past the frame rectangle, rate and count
        advances, names = {}, {}
        while at < len(data):
            header = struct.unpack_from("<H", data, at)[0]
            at += 2
            code, length = header >> 6, header & 63
            if length == 63:
                length = struct.unpack_from("<I", data, at)[0]
                at += 4
            body = data[at:at+length]
            at += length
            if code == 75 and body[2] & 0x80:  # DefineFont3 with layout
                ident, flags = struct.unpack_from("<HB", body)
                start = 5 + body[4]
                count = struct.unpack_from("<H", body, start)[0]
                table, wide = start + 2, 4 if flags & 8 else 2
                codes = table + int.from_bytes(body[table+count*wide:table+(count+1)*wide], "little")
                widths = struct.unpack_from(f"<{count}h", body, codes + count*2 + 6)
                advances[ident] = {chr(c): w / 20480 for c, w in
                                   zip(struct.unpack_from(f"<{count}H", body, codes), widths)}
            elif code == 76:  # SymbolClass: the names the fonts are known by
                entry = 2
                for _ in range(struct.unpack_from("<H", body)[0]):
                    ident = struct.unpack_from("<H", body, entry)[0]
                    end = body.index(0, entry + 2)
                    names[ident] = body[entry+2:end].decode()
                    entry = end + 1
        fonts.update({names[i]: glyphs for i, glyphs in advances.items() if i in names})
    return fonts


def lines_needed(fonts, language, text, size, width):
    """Greedy wrapping; Japanese and Chinese may break after any character."""
    order = [*FONTS.get(language, DEFAULT_FONTS), "NotoSans"]
    def measure(part):
        return size * sum(next((fonts[f][c] for f in order if c in fonts[f]), 1) for c in part)
    words = list(text) if language in ("ja", "zh-cn") else re.findall(r"[^ ]+ *", text)
    lines, line = 1, ""
    for word in words:
        if line and measure((line + word).rstrip()) > width:
            lines, line = lines + 1, ""
        line += word
        assert measure(line.rstrip()) <= width, (language, text)
    return lines


def reported_texts():
    """Every literal the mod reports, with the file it is in."""
    for name in ('native.c', 'planner.h', 'transaction.h', 'ui.h'):
        source = (ROOT/name).read_text()
        for call in re.findall(r'\breport\((?!const\b)(.*?)\);', source, re.S):
            for literal in re.findall(r'"(?:[^"\\]|\\.)*"', call):
                yield name, json.loads(literal)


def blob(room="Attic", variant=2):
    name = b"set_80s_table"
    raw_room = room.encode()
    return (struct.pack("<IQ", 1, len(name)) + name + struct.pack("<QQ", variant, len(raw_room)) +
            raw_room + struct.pack("<5i", -3, 4, 900123, -1, 1))


class Checks(unittest.TestCase):
    def test_release_asset_gate(self):
        dll = ctypes.CDLL(str(ROOT / "build/AutoFurniture.dll"))
        gate = dll.AutoFurnitureValidateAssetsW
        gate.argtypes = [ctypes.c_wchar_p, ctypes.c_wchar_p]
        status = dll.AutoFurnitureAssetStatusW
        status.argtypes = gate.argtypes
        self.assertEqual(status(None, "Mewgenics.exe"), 0)
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory) / "External mods with spaces and \u00f1"
            assets_dir = base / "AutoFurniture"
            shutil.copytree(ROOT / "build/data-mod", assets_dir)
            command = subprocess.list2cmdline(["Mewgenics.exe", "-modpaths", str(assets_dir)])
            for module in (base / "AutoFurniture.dll", assets_dir / "AutoFurniture.dll"):
                self.assertEqual(gate(str(module), command), 1)
                self.assertEqual(status(str(module), command), 1)
                self.assertEqual(gate(str(module), "Mewgenics.exe"), 0)
                self.assertEqual(status(str(module), "Mewgenics.exe"), 2)
                self.assertEqual(gate(str(module), command + "-disabled"), 0)
            module = str(base / "AutoFurniture.dll")
            self.assertEqual(gate(module, subprocess.list2cmdline(["Mewgenics.exe", "-modpaths", str(base), str(assets_dir)])), 0)
            self.assertEqual(status(module, subprocess.list2cmdline(["Mewgenics.exe", "-modpaths", str(base), str(assets_dir)])), 4)
            for name in ("auto_furniture.swf", "swflist.gon.append"):
                file = assets_dir / "swfs" / name
                original = file.read_bytes()
                file.write_bytes(original + b"mismatch")
                self.assertEqual(gate(module, command), 0)
                self.assertEqual(status(module, command), 3)
                file.unlink()
                self.assertEqual(gate(module, command), 0)
                self.assertEqual(status(module, command), 5)
                file.write_bytes(original)
            self.assertEqual(gate(module, command), 1)

    def test_ui_button_accents_and_wand_inset(self):
        movie = assets.Movie()
        with tempfile.TemporaryDirectory() as directory, \
             patch.object(assets, "__file__", str(Path(directory) / "assets.py")), \
             patch.object(assets, "Movie", return_value=movie), \
             patch.object(movie, "paper", wraps=movie.paper) as paper, \
             patch.object(movie, "polygon", wraps=movie.polygon) as polygon, \
             patch.object(movie, "box", wraps=movie.box) as box, \
             patch.object(movie, "field", wraps=movie.field) as field:
            assets.build()
            paper.assert_any_call(18, 370, 132, 38, fill=assets.CALCULATE_FILL)
            paper.assert_any_call(162, 370, 132, 38, fill=assets.APPLY_FILL)
            paper.assert_any_call(0, 0, 32, 32)
            for i in range(24):
                box.assert_any_call(18+i*23.5, 509, 21.5, 7, assets.BAR_FILL)
            self.assertEqual(assets.BAR_FILL, (122,158,92,255))
            labels = [call.args[5] for call in field.call_args_list if len(call.args) > 5]
            self.assertIn("Calculate", labels)
            self.assertNotIn("Preview", labels)
            with (Path(directory) / "build/data-mod/data/text/combined.csv.append").open(encoding="utf-8",newline="") as stream:
                next(stream)
                rows = list(csv.DictReader(stream))
            self.assertEqual(rows,localization.read_catalog())
            calculate=next(row for row in rows if row['KEY']=='AUTO_FURNITURE_CALCULATE')
            self.assertEqual(calculate["en"],"Calculate")
            self.assertEqual(calculate["zh-cn"],"\u8ba1\u7b97")
            self.assertTrue((Path(directory)/'build/translations.h').is_file())
            for i in range(5):
                field.assert_any_call(118+i*94, 476, 72, 28, 18, align=0)
            # Shade and three paper polygons precede the four wand polygons.
            for call in polygon.call_args_list[4:8]:
                for x, y in call.args[0]:
                    self.assertTrue(5 <= x <= 27 and 5 <= y <= 27)

    def test_translation_catalog(self):
        rows=localization.read_catalog()
        for row in rows:
            for language in localization.LANGUAGES:
                self.assertTrue(row[language],(row['KEY'],language))
                # A long text left in English has not been translated.
                if language!='en' and len(row['en'])>12:
                    self.assertNotEqual(row[language],row['en'],(row['KEY'],language))
        english={row['en'] for row in rows}
        # Startup failures hide the panel. Command-probe and PASS logs stay English.
        diagnostic={
            'DISABLED: disposable-save marker absent or state unreadable.',
            'DUMP COMPLETE: disposable campaign verified.',
            'Auto Furniture ', ' ready.',
            'Expected preview ROOM SELECTED_MASK TARGET_MASK C S H M [A]',
            'Unknown diagnostic command.',
            'Returned 2 items to inventory.',  # Native self-test only; live counts use AF_RETURNED.
        }
        for name,text in reported_texts():
            if text not in diagnostic and not text.startswith(('APPLY PASS:','UNDO PASS:','UNDO SETTLED:')):
                self.assertIn(text,english,(name,text))
        with tempfile.TemporaryDirectory() as directory:
            path=Path(directory)/'translations.csv'
            def write(values):
                with path.open('w',encoding='utf-8',newline='') as stream:
                    writer=csv.DictWriter(stream,fieldnames=list(rows[0]))
                    stream.write('reserved\n')
                    writer.writeheader();writer.writerows(values)
            for change in ({'zh-cn':'%1'},{'zh-cn':'%n'},{'zh-cn':'[bad]'},
                           {'en':''},{'zh-cn':'x'*512},{'KEY':'bad key'}):
                write([{**rows[0],**change}])
                with self.assertRaises(ValueError):localization.read_catalog(path)
            write([rows[0],rows[0]])
            with self.assertRaises(ValueError):localization.read_catalog(path)
            write([{**rows[0],'zh-cn':''}])
            with patch.object(localization,'read_catalog',return_value=localization.read_catalog(path)):
                localization.build(Path(directory))
            with (Path(directory)/'data-mod/data/text/combined.csv.append').open(encoding='utf-8',newline='') as stream:
                next(stream);fallback=next(csv.DictReader(stream))
            self.assertEqual(fallback['zh-cn'],fallback['en'])

    def test_translations_fit_the_panel(self):
        if GAME is None:
            self.skipTest("pass --exe to measure with the game's fonts")
        fonts=game_fonts(GAME)
        rows={row['KEY'].removeprefix('AUTO_FURNITURE_'):row for row in localization.read_catalog()}
        reported={text for _,text in reported_texts()}
        statuses=[key for key,row in rows.items() if row['en'] in reported or key in ('SEARCH_BEST','RETURNED')]
        stats=('COMFORT','STIMULATION','HEALTH','MUTATION','APPEAL','TOTAL')
        for language in localization.LANGUAGES:
            # The widest stat name with three digits and a sign; RETURNED counts pieces.
            values=[rows[stat][language]+' -999' for stat in stats]
            for key in statuses:
                for value in ['2048'] if key=='RETURNED' else values:
                    text=rows[key][language].replace('%1',value)
                    # The status field is 564 wide with two lines, less Flash's 2 px margins.
                    self.assertLessEqual(lines_needed(fonts,language,text,17,560),2,(key,language,text))
            for key in ('CALCULATE','STOP'):  # button 18, 124 wide
                self.assertEqual(lines_needed(fonts,language,rows[key][language],22,120),1,(key,language))

    def test_native_translation_round_trips(self):
        rows=localization.read_catalog()
        with tempfile.TemporaryDirectory() as directory:
            fixture=Path(directory)/'translations.txt'
            fixture.write_text(''.join(
                row['en']+'\n'+row[language]+'\n'+
                row[language].replace('%1','2048').replace('%2','4096')+'\n'
                for language in localization.LANGUAGES for row in rows),encoding='utf-8')
            result=subprocess.run([str(ROOT/'build/test_ui.exe'),str(fixture)],
                                  capture_output=True,text=True,check=True)
            self.assertIn(f'Native translation round trips: {len(rows)*10} passed.',result.stdout)

    def test_fixture_preserves_all_owned_records(self):
        with tempfile.TemporaryDirectory() as directory:
            src, dst = (Path(directory) / n for n in ("source.sav", "fixture.sav"))
            items = {1: blob(), 2: blob("", 0)}
            with closing(sqlite3.connect(src)) as db, db:
                db.execute("CREATE TABLE furniture(key INTEGER PRIMARY KEY, data BLOB) STRICT")
                db.executemany("INSERT INTO furniture VALUES (?,?)", items.items())
            original = src.read_bytes()
            fixture(src, dst)
            self.assertEqual(src.read_bytes(), original)
            self.assertEqual(records(dst), {**items, MARKER_ID: items[2]})
            with self.assertRaises(ValueError):
                fixture(src, dst)

    def test_parser_rejects_truncation_and_unknown_tail(self):
        self.assertEqual(decode(blob())[2:4], ("Attic", (-3, 4, 900123, -1, 1)))
        for data in (blob()[:-1], blob() + b"?", b"\x02\x00\x00\x00"):
            with self.assertRaises((ValueError, struct.error)):
                decode(data)

    def test_loader_does_not_replace_existing_mods(self):
        original = b"[Chainloader]\r\nEnabled=1\r\n[LoadOrder]\r\nMod1=Existing.dll\r\n[Other]\r\nx=2\r\n"
        result = loader_config(original, Path("Probe.dll"))
        self.assertIn(b"Mod1=Existing.dll\r\n", result)
        self.assertIn(b"Mod2=Probe.dll\r\n[Other]", result)
        with self.assertRaises(ValueError):
            loader_config(b"No section", Path("Probe.dll"))

    def test_native_snapshot_guards(self):
        for name in ("AutoFurnitureProbe", "AutoFurniture"):
            dll = ctypes.CDLL(str(ROOT / f"build/{name}.dll"))
            dll.AutoFurnitureProbeSelfTest.restype = ctypes.c_int
            self.assertEqual(dll.AutoFurnitureProbeSelfTest(), 0, name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--exe", type=Path)
    args, rest = parser.parse_known_args()
    GAME = args.exe and args.exe.parent
    unittest.main(argv=sys.argv[:1] + rest)
