# Auto Furniture (packing fork)

This is a fork of [Auto Furniture](https://github.com/anitosq/mewgenics-mods/tree/main/mods/auto-furniture)
by anitosq, MIT licensed, based on version 0.2.3 (upstream commit 5b28c8d). It searches longer
and finds much better layouts, and adds a Lower direction for each stat, so a room can aim for
low or negative values, such as a fighting room. Report problems with this fork here, not to anitosq.

Arrange rooms automatically using furniture you own. Choose which stats to
improve, set optional Min and Max values, keep pieces pinned, or return
furniture from one room or the whole house. Includes one-step Undo.

Version 0.5.0 requires Windows x64, Mewgenics 1.1.21239 (Steam build 25143593),
and [Mewjector](https://www.nexusmods.com/mewgenics/mods/218) API 3 or newer.

Original: [Nexus Mods](https://www.nexusmods.com/mewgenics/mods/538) |
[GitHub](https://github.com/anitosq/mewgenics-mods/tree/main/mods/auto-furniture)

## Install

Close the game and back up your saves before installing.

- Vortex: install the ZIP, enable and deploy it. Enable Auto Furniture in
  Load Order, then launch through Vortex.
- Mewtator: import the ZIP, enable Auto Furniture and DLL Mod Support, then
  launch through Mewtator. Mewjector must be installed in the game directory.
- Manual: extract the AutoFurniture folder into the game's mods folder, then
  move AutoFurniture.dll out of it into mods. Include the full path to
  mods/AutoFurniture in the game's -modpaths launch arguments alongside your
  other asset mods. Keep Mewjector enabled and scanning mods.

Keep only one installation. The DLL and asset folder must come from the same
archive. If switching managers, remove the previous installation first.

To remove, close the game and uninstall through your manager (deploy afterward
in Vortex). For manual installs, remove the DLL, AutoFurniture folder and its
launch argument. Furniture you placed remains in the save.

### If the wand is missing

For an installation inside the game's `mods/AutoFurniture` folder, close the
game and run `Launch Auto Furniture.exe` in that folder. It starts Mewgenics
with the UI asset paths enabled, fixing a launch that omitted `-modpaths`.
Reinstall the complete ZIP first so the launcher and DLL match.

The launcher keeps the order in `mods/modlist.txt` and requires Auto Furniture
to be enabled there. For a manual installation with no mod list, it supports
Auto Furniture as the only asset-mod folder. It refuses missing or mismatched
files, an unsupported game executable, or an already-running game. It does
not edit files, save data, Steam settings or manager settings.

Use your manager for external Mewtator installations, custom loader settings
or custom game arguments. The recovery launcher handles the in-game `mods`
layout used by Vortex and the manual instructions above. Its optional
`--check` argument validates the setup and prints the launch command without
starting the game.

The DLL and UI files must both load. Launch through the manager where you
enabled Auto Furniture. Starting directly from Steam without the asset launch
arguments can load the DLL while leaving its UI disabled.

For a manual installation, confirm these files exist under the game folder:

```text
mods/AutoFurniture.dll
mods/AutoFurniture/swfs/auto_furniture.swf
mods/AutoFurniture/swfs/swflist.gon.append
mods/AutoFurniture/data/text/combined.csv.append
```

In Steam's game Properties, add `-modpaths "FULL PATH TO mods/AutoFurniture"`
to Launch Options, replacing the quoted text with the actual folder path.
If you already use `-modpaths`, add the quoted folder alongside your other mod
folders without removing them. Vortex and Mewtator users should manage this
through their manager instead.

After entering furniture-placement mode, check `mod_logs/chainloader.log`.
The log reports whether the asset folder is disabled, UI files are missing
or mismatched, two adjacent folders are enabled, or the executable is unsupported.
For missing or mismatched files, reinstall the complete ZIP so the DLL and assets
come from the same version. For an executable error, confirm the required game
version above. Share the new log if the problem persists.

## Use

Enter furniture-placement mode and click a room's wand. Select Comfort,
Stimulation, Health, Mutation, Appeal, or any combination. Click Calculate,
compare Before and Best found, then Apply. Calculate alone moves nothing.

### While it searches

A search takes about 5 seconds. The game keeps running, a progress bar fills,
and Best found updates as better layouts turn up. Calculate turns into Stop.
Stop ends the search early and keeps the best layout found so far, which you
can then Apply. Until the search ends, only Stop and close work.

- A pause menu or another screen over the panel hides it. The search goes on,
  and the panel comes back with the result.
- Switching to another window does not stop the search.
- Closing the panel (also with Escape), leaving furniture mode or changing
  scene cancels the search. Click Calculate again to start a new one.

If nothing better than your room is found, the panel says so and your layout
stays.

### Raising and lowering stats

Each stat's box cycles on every click: blank (ignored), X (raise), then a
minus sign (lower), then blank again. A lowered stat aims for 0 or below, or
for Max or below if you set one. Raised and lowered stats can be mixed in one
calculation.

Meeting every Min and Max comes first. After that the total of the raised
stats is made as high as possible: one raised stat can gain much more than
another. Going further below a lowered stat's target counts for nothing. If
you only lower stats, their total is made as low as possible. When the targets
cannot all be met, you get the closest layout found, and the panel says that
some are unmet.

The interface follows your game language: English, Spanish, French, German,
Italian, Brazilian Portuguese, Russian, Korean, Japanese or Simplified Chinese.
If the panel does not show a new language, close it and open it again.

- For a raised stat, Min is a best-effort target and Max is a limit. For a
  lowered stat, Max is the target and Min is the limit. Leave either blank for
  no bound. Zero is an explicit bound and negative bounds are allowed. When
  both are set, Max must exceed Min.
- Unselected stats may decrease; review all five results. Appeal is the
  selected room's contribution, not the whole-house total.
- Pins keep placed pieces and their supports in position.
- Utility fill never adds a piece that works against any stat's direction.
- Include utility furniture allows pieces such as food storage boxes to be
  rearranged and added to remaining space. Off leaves placed utility pieces
  fixed and unused ones in inventory. Storage capacity itself is not optimized.
- Return room and Return all rooms send normal furniture, including utility
  pieces, back to inventory. These actions ignore pins. Poop and the game's
  auto-feeder stay in place.
- Undo restores the last successful mod action. Use it before manually moving
  furniture, leaving the scene, or reloading; undo history is not saved.
- Clear resets selections, bounds, utility inclusion and pins without moving
  furniture or clearing Undo.

Only loose inventory and the selected room are used. Furniture is never taken
from other rooms. The search uses horizontal mirroring, not rotation or
vertical flipping. Shapes, supports and inventory limits can leave gaps.
The search is good but not exact: Best found may not be the best layout
possible, and two searches can give different results.

Mouse and keyboard required. The mod stays inactive on unsupported game builds
or missing, disabled or mismatched UI assets. If room contents change after
calculation, calculate again. Other mods' loaded furniture stats are respected;
compatibility with every furniture mod is not guaranteed.

## Development

See DEVELOPMENT.md in this fork's source code for build and check commands.
Code: MIT; see [LICENSE](LICENSE) and [notices](THIRD_PARTY_NOTICES.md)
with their [licence texts](THIRD_PARTY_LICENSES.txt).
