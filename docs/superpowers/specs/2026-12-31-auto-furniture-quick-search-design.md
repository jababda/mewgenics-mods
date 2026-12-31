# Auto Furniture: quick search

Status: the owner chose this on 31 December 2026, after a correction to the measurements, over the exact solver planned earlier that day (see git history). Items marked **(my call)** were chosen by Claude, not the owner.

## Why

The 0.4.0-pack.1 search gives poor layouts. For the goal "Comfort, Stimulation, Health and Mutation at 0 or below, Appeal as high as possible" in the owner's attic it reaches Appeal 57-65. The best possible is 83. A longer search is fine if the panel clearly shows that it is working and the game has not crashed.

## Goals

- Find a layout close to the best possible in 5 seconds, inside the mod.
- Show progress throughout, with the game running normally.
- Never suggest a layout that scores below the player's current one, unless the current one breaks a hard limit.

## Non-goals

- Proving that a layout is the best possible.
- Planning several rooms at once, turning furniture upside down, or supporting other game versions, Linux or Proton.

This would be a failure even if the search is good: the game stutters, freezes or crashes, or a suggested layout cannot be placed.

## The room, and what a layout must obey

A room is a side-on grid, stored bottom row first. The game gives each square a value: 0 free, 1 solid, 2 surface, 5 overlay, 6 and 8 out of bounds, 7 cats only. Each piece is a set of squares: 1 solid, 2 solid with a surface, 3 needs a surface at that square, 4 clearance, 5 overlay.

- Solid and overlay squares (1, 2, 5) never overlap.
- Every "needs a surface" square lies on a room surface or on another piece's surface.
- Clearance may overlap furniture but may not leave the room.
- Furniture must be placeable one piece at a time, so nothing can end up holding itself up.

## Approaches

| | Approach | For | Against |
|---|---|---|---|
| A | Exact solver (OR-Tools) in a separate program | 83 in the owner's attic, usually proven best | About 21 MB, 0.7-2.7 GB of memory, up to 2 minutes, a second program to manage |
| B | **Remove-and-refill search inside the mod. Chosen by the owner.** | 82 in 5 s; small; nothing extra to manage | Usually 1-3 points below the best; cannot prove a result |

## Measurements

Goal "low" is the goal above. 5 seconds, 6-9 threads, on the owner's PC. Every layout was checked by a separate copy of the rules. "Floor" is a plain 16x7 room whose border is assumed to be surface.

| Furniture | Room | Quick search | Best known |
|---|---|---|---|
| Owner's | attic | 82 | 83, proven |
| Owner's | floor | 74 | 75, proven |
| Every piece x1 | attic | 116 | 117, proven |
| Every piece x2 | attic | 145 | 148 |
| Every piece x2 | floor | 124 | 127 |

Searching for 30 s gave the same 82 and 74, and 147 for every piece x2 in the attic. So the search stops at 5 s.

## Design

### Search

Several threads each repeat this until time is up: empty a small area, refill it in a random order that favours valuable, small pieces, and keep good results. The search starts from the current layout. At the end, special pieces such as food boxes are added to free space if enabled and if they harm no stat, as now.

It is C++ compiled into `AutoFurniture.dll` by the mod's existing compiler, behind a small C interface. It works on its own copies of the room data and never touches game memory.

### Goals

- A lowered stat must reach 0 or below, or Max if one is set. Its Min stays a hard floor, as now.
- A raised stat's Min, if set, is a target. Its Max is a hard limit, as now.
- Meeting targets comes first. Then the total of the raised stats is made as high as possible. This replaces the rule that favours the stat with the smallest gain **(my call, told to the owner)**.
- If only lowered stats are selected, their total is made as low as possible **(my call, told to the owner)**.

### What the game does during a search

| What happens | What the mod does |
|---|---|
| Game keeps running normally | The game never waits for the search. Search threads run below normal priority on half the CPU's threads, at least 1 and at most 12 |
| Player clicks or types | The open panel already blocks the room. During a search the panel accepts only Stop and close, so a stray click cannot lose the search |
| Pause menu or another screen covers the panel | The panel hides, the search continues, and the panel returns with the result. Today this cancels the search |
| Player switches windows or minimises | The search continues and the result waits |
| Player closes the panel, leaves furniture mode or changes scene | The search is cancelled |
| Player leaves the house | The search ends by itself within 5 s and its result is dropped |
| Furniture changes anyway | Apply already checks for this and asks for a new calculation |
| Memory runs out during a search | The error is caught, and the best layout so far is kept |
| Game closes | The search threads end with it |

### Panel and loading indicators

    Searching... Best so far: Appeal 81.
    [##############                          ]        [ Stop ]

    Best layout found: Appeal 82.
    No better layout found. Your current layout stays.

- **Bar:** fills over the 5 seconds. Its position comes from the search threads, so it stops moving if they stop. This is the sign that the search is alive.
- **Best found column:** updates as better layouts arrive.
- **Calculate** becomes **Stop** during a search. Apply, Undo, Pins, Clear and Return are greyed out until it ends. After Stop, the best layout so far can be applied.
- With several raised stats the text says "Total" instead of a stat name.
- New text goes through `translations.csv` in all ten languages.

### Removed

The old search, its scoring and its gap fill in `rules.h`; `search_worker` and its 1.2 s budget in `planner.h`; their tests. The OR-Tools build script and the solver program started earlier on this branch.

## Tests

1. **Full catalogue.** A script reads the player's installed game files and generates rooms with one, two and three copies of every ordinary piece. The game's data is not committed.
2. **Owner's furniture.** The repo gets a list of piece names, rarity and counts, with no save data.
3. **Rules.** Layouts from tests 1 and 2 are checked by a separate Python copy of the rules.
4. **Goals.** Min, Max, lowered-only, unreachable targets, pins, special pieces, and a current layout that is already the best.
5. **In-game behaviour, simulated.** Stop, close, cover, uncover, restart at once, out of memory.
6. **In the game.** The owner runs the attic goal and checks the indicators, smoothness, pausing, switching windows, Apply and Undo.
