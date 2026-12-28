# Cat To Front (Mewgenics DLL mod, v0.1.0, untested in game)

When cats pile up in a house room, the cat you point at or pick is drawn on top of the others,
and it stays on top after the mouse moves away until you pick another cat.

"Forefront" here means drawing order: the cat is painted over the cats it overlaps. It does not
move the cat in the room.

## Install (Vortex)

1. Needs Mewjector (API 3) and, for DLLs inside mod folders, the Mewjector Bridge Vortex add-on.
2. Drag `CatToFront-0.1.0.zip` into Vortex's Mods page, enable it, deploy.
3. Start the game, go to the house, hover or click a cat that sits behind others.
4. Look in `<game folder>\mod_logs\chainloader.log` for `[CatToFront]` lines.

Only Mewgenics 1.1.21239 is supported. On any other build the mod logs
"Game build not supported" and does nothing.

## How it works

- Every frame the game puts each thing it draws into a render layer as an item with a depth key.
  Right before a sorted layer is drawn, the game sorts it by key, largest first, so the item with
  the smallest key is painted last, on top.
- The house highlight outline is drawn by putting the highlighted cat's drawing into a flat
  "mask" layer (draw mode 3) too. The mod reads that layer to know which cat is highlighted.
- The mod hooks `Camera::render` and `Camera::RenderOneLayer` and, just before the sort, gives the
  highlighted cat's item a key one step nearer than every other item in that layer.
- To tell cats from furniture, it finds the `HouseCat` objects in the House scene (as Quick
  Cleanup does) and learns which pointer inside a HouseCat leads to its drawing.
- It reads game memory only through checked reads and writes nothing but that one sort key,
  which the game rebuilds every frame.

## What still needs checking in the real game

The render facts come from research on fights (same engine, same build). The house side is
inferred, so v0.1.0 writes a probe log. The lines that matter:

- `loaded: 2 of 2 draw hooks installed`: hooks are in.
- `Cat link: N cats ... renderer offset 0x.. ... N cats linked`: it can tell which drawing is a cat.
  If it says `0 cats linked`, set `RequireCatMatch=0` in `cat_to_front.ini` to test anyway.
- `Probe n: ...` followed by one line per layer: shows which layer holds the cats (`cats` > 0),
  whether it is sorted, its mode, and whether any layer has `highlighted` > 0.
- `Front cat is now 0x...`: the mod picked a cat. If this never appears while hovering cats,
  the outline is not in a mode-3 layer in the house; the probe lines show which mode it uses,
  and `HighlightModes` can be changed (bit mask, 4 = mode 2, 8 = mode 3).

## Settings (`cat_to_front.ini`, next to the DLL)

| Key | Default | Meaning |
|---|---|---|
| Enabled | 1 | 0 turns the mod off |
| Sticky | 1 | last highlighted cat stays on top |
| RequireCatMatch | 1 | only cats come forward, not furniture being placed |
| HighlightModes | 8 | draw modes that count as the outline mask (bit mask) |
| MaxHighlighted | 2 | more highlighted cats than this at once = unclear, change nothing |
| Probe | 1 | write test info to the log (at most 20 snapshots a session) |

## Build

On Windows with Python 3, Zig 0.15.2 and a WSL distribution that has `cc`:

```powershell
python -B build.py --zig "<toolchain>/zig.exe"
```

This runs both tests in WSL, builds `build/CatToFront.dll` and packs `dist/CatToFront-<version>.zip`.

Alternatives: `sh build.sh` on Linux with MinGW-w64 (tests, DLL and zip), or `build.bat` in an MSVC
x64 prompt (DLL only).

- `test/test_logic.c`: the sort-key logic.
- `test/test_process.c`: the real hook code run against a fake game laid out with the same offsets
  (house found, cats linked, outlined cat drawn last, furniture ignored, sticky, no effect outside
  the house, hands off a layer with a custom sort).

## Shared code

`refresh_house()` (find the House scene and its HouseCats) and `learn_ownership()` (link a cat to
its drawing) are the parts a "highlight a cat's relatives" mod would also need.

## Credits

See `THIRD_PARTY_NOTICES.md`. MIT licensed.
