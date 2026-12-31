# Building Auto Furniture

Requires Python 3, Zig 0.15.2, Windows x64 and the supported Mewgenics executable.
Run from the repository root:

```powershell
python -B auto-furniture/build.py --exe "<game folder>/Mewgenics.exe" --zig "<zig>"
python -B auto-furniture/search/build_search.py --zig "<zig>" --test
python -B auto-furniture/test_probe.py --exe "<game folder>/Mewgenics.exe"
python -B auto-furniture/test_launcher.py --exe "<game folder>/Mewgenics.exe"
python -B auto-furniture/test_catalogue.py --game "<game folder>"
python -B auto-furniture/package.py
```

`<zig>` is the path to `zig.exe`. The build compiles the mod as C and the search
as C++, links them with `zig c++`, fails if the DLL needs a library that does not
come with Windows, and runs the UI checks in `test_ui.c` with assertions enabled:
idle read counts, modal input blocking, the locked panel during a search, Stop,
covering and closing, and retained control lifetime guards.

The build rejects executables other than SHA-256
`4127cd6a792ae528bca6f65a8873dd61789591937d87656c2b586a5e30eb77ea`.
Runtime startup validates executable identity, hook entry bytes and the enabled
UI assets. The shared startup guard supports Vortex's sibling DLL and Mewtator's
nested DLL, including external asset paths.

The packager requires a clean source commit and emits a deterministic allowlisted
ZIP, checksum and payload manifest. `THIRD_PARTY_LICENSES.txt` holds the licence
texts of the libraries Zig links in; check it again if the compiler or its flags
change. Build and package outputs are ignored.
Do not publish the diagnostic DLL or any files under work.

The recovery launcher is built after the DLL, with its exact DLL hash embedded
alongside the supported executable and UI hashes. It uses the shared file-hash
and asset gate code. Its `--check` mode performs preparation without launching.
The launcher tests copy the supported executable as a read-only file fixture;
they never execute it. A harmless native argument recorder exercises the actual
CreateProcess call, working directory, literal arguments and existing-process
detection. No test installs into the real game or reads saves.

`test_probe.py` checks native snapshot safety, UI layout fixtures, input bounds,
asset pairing and disposable-save helpers. These are offline checks, not proof of
in-game rendering or a full manager lifecycle.

## The layout search

`search/` holds the search that is compiled into the DLL:

- `quick.cc`: empties a small box of the room, refills it, keeps good results,
  for 5 seconds. Then adds utility pieces to free space if they harm no stat.
- `placements.cc`: every position where each piece could go.
- `goal.cc`: scoring, using the rules in `rules.h`. Meeting targets comes first,
  then the total of the raised stats.
- `search_api.h` and `search_api.cc`: the C interface the mod uses. The search
  runs on its own thread, the game thread never waits for it, and it works on
  copies of the room data. It uses half the logical processors, at least 1 and at
  most 12, below normal priority.
- `problem.cc` (a text form of a room, documented in `problem.h`) and
  `run_problem.cc` are for tests only.

`build_search.py --test` builds `test_search.exe`, `run_problem.exe` and
`test_api.exe` in `build/`, checks that `search_api.h` compiles as C, and runs
`test_search.exe` (rules, goals, search) and `test_api.exe` (start, stop, abandon
and failures through the C interface). Without `--test` it only builds. Build
one Zig C++ program at a time.

`test_catalogue.py` has its own copy of the placement rules, written from the
design and not from `rules.h`. Without `--game` it checks only those rules and
`test_data/owned.csv`. With `--game` it also reads the installed game's
furniture, runs `build/run_problem.exe` on full rooms (so run `build_search.py`
first) and checks every layout and a minimum total for each. It takes about half
a minute and measures speed, so run nothing heavy beside it.

## Not yet checked in the game

The search and its panel have only been tested outside the game. Still to check:

- The attic goal (four stats lowered, Appeal raised) reaches about 82.
- The progress bar fills, the new texts fit, and the game stays smooth.
- Pause during a search and return; the panel redraws with the result.
- Switch windows during a search and return.
- Stop, Apply and Undo.
- Close the panel during a search and calculate again.
- The DLL loads through Mewjector beside other mods.
- Changing language with the panel open.

`session.py` supports backed-up, disposable campaign testing. Read its commands
and safeguards before using it; never replace intentional player progress.

## Localization

`translations.csv` contains the main panel, Pins, room names, tooltip and player
status messages for all ten languages in the current game's `combined.csv`:
English (`en`), Spanish (`sp`), French (`fr`), German (`de`), Italian (`it`),
Brazilian Portuguese (`pt-br`), Russian (`ru`), Korean (`ko`), Japanese (`ja`)
and Simplified Chinese (`zh-cn`). Stat terminology follows the game; the Russian
Appeal label is abbreviated to fit. These are our draft translations, not
community-reviewed translations. Diagnostic logs remain English.

Edit the UTF-8 CSV with a CSV-aware editor. Keep both header rows, the stable
`AUTO_FURNITURE_` keys and each message's `%1`/`%2` placeholders. Placeholders may
be reordered but not added or removed. Quote fields containing commas. Do not
add game markup. `localization.py` validates the table and generates the English
fallback header and `data/text/combined.csv.append`. Empty language cells become
English in the generated file. The package includes the generated CSV; it does
not include the source CSV or diagnostic DLL.

The UI uses the game's selected language and native fonts. It resolves strings
when entering furniture mode and opening a room panel, not on every frame.
A screen that covers the house hides the panel; texts are read again when it is
uncovered.
Missing keys, empty or oversized text, invalid Unicode, mismatched placeholders
and unexpected markup retain the built-in English label. CSV edits need a game
restart. Text files remain editable and are not part of the DLL/SWF pairing hash.
Normal rooms get localized names; unknown modded room names stay readable.

With `--exe`, `test_probe.py` measures every status text in all ten languages with
the game's fonts (two 564-pixel lines at size 17), and Calculate and Stop against
their button. Without it that check is skipped.

The build's native tests cover Unicode conversion and truncation, fallback,
placeholder formatting, room names, status translation and English diagnostics.
The Python checks cover complete language columns, invalid catalogs, status
coverage, generated assets and the existing safety guards. The native UI test
also accepts a generated fixture covering every catalog/language pair. It
checks UTF-8/UTF-16 round trips, native status lookup, placeholder substitution,
returned-item counts and Undo diagnostic-to-player-message mapping. The installed
Edmundm font metrics were also used to check 144 fully covered labels; the
Spanish Clear label was shortened after this check. Fallback fonts still need
in-game checks. Neither offline check establishes visual correctness.

Localization ships since 0.2.0. Do not replace frozen release archives.

The two records below are from earlier versions. Texts added since then, including
all search messages, are unreviewed drafts that have not been seen in the game.

### Full-language verification (0.2.0)

On 6 October 2026, the owner reported testing the happy path in every supported
language, with no untranslated, clipped or missing text, then closed the game.
The managed session used the disposable rightmost Home (slot 3) and the existing
mod collection. This is owner-reported happy-path evidence, not an isolated-mod
test or proof that every error branch was triggered.

Private evidence is under `work/20261006-210838`; pre-launch logs, the active mod
list and tested file hashes are in `work/localization-launch-20261006-210837`.
Cleanup restored the installed DLL and loader configuration byte-for-byte, all
save-file hashes matched, and the active-session journal was removed.

The follow-up source audit found all 43 player status/error messages represented
in the 73-key catalog across ten languages. This includes invalid bounds, no
selection, infeasible Max, unmet Min, stale results, unsupported furniture,
busy or unreadable rooms, failed placement, rollback warnings, empty returns and
Undo failures. Empty Pins, pagination, rarity suffixes and room-name templates
are also covered. Eight offline checks passed, including all 730 native
translation round trips. No product changes were needed for this follow-up.

Font-metric checks found all 258 status strings fully covered by Edmundm's
metrics fit within two 564-pixel lines at size 17. This does not prove native
wrapping or fallback-font rendering: rare error messages have not been visually
verified in-game, and destructive failure conditions were not injected into the
save. Startup/diagnostic logs intentionally remain English; unknown modded room
names retain their readable identifier, and item names use the game's own
localization with the existing identifier fallback.

### One-button prototype evidence

On 6 October 2026, the owner tested the diagnostic build on the disposable
slot-3 copy with the existing mod collection. Their screenshot shows the
Simplified Chinese Calculate label with readable glyphs, centered in its button.
They confirmed switching back to English restores Calculate in the same session.
This verifies the CSV lookup and native font rendering for that label. Calculation
completion was not explicitly confirmed; this was not an isolated-mod test.
The build, native UTF/fallback checks and six Python checks passed. After normal
exit, cleanup restored the installed DLL and loader configuration byte-for-byte;
all save-file hashes matched the pre-test backup. No release was packaged or
published. The remaining UI text was English in that prototype. It used the
older example's `zh` header; the full catalog now matches the current game's
`zh-cn` header in the same column position.
