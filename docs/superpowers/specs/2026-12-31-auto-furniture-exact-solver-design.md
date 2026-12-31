# Auto Furniture: exact solver

Status: approved by the owner on 31 December 2026, who asked that the plan cover what the game does during a search and the loading indicators. Those two sections were added after approval. Items marked **(my call)** were chosen by Claude, not the owner.

## Why

The 0.4.0-pack.1 search gives poor layouts. For the goal "Comfort, Stimulation, Health and Mutation at 0 or below, Appeal as high as possible" in the owner's attic it reaches Appeal 57-65. The best possible is 83. The owner accepts a slower search if the panel clearly shows that it is working and the game has not crashed.

## Goals

- Find the best layout, or say how far from the best the result could be.
- Show progress at least once a second. The game keeps running throughout.
- Work with any furniture collection, up to several copies of every piece in the game.

## Non-goals

- Planning several rooms at once, or moving furniture out of other rooms.
- Turning furniture upside down. The mod only mirrors pieces.
- Supporting other game versions, Linux or Proton.

This would be a failure even if the solver works: the game stutters or freezes, a solver keeps running after the game closes, or a suggested layout cannot be placed.

## The room, and what a layout must obey

A room is a side-on grid, stored bottom row first. The game gives each square a value: 0 free, 1 solid, 2 surface, 5 overlay, 6 and 8 out of bounds, 7 cats only. Each piece is a set of squares: 1 solid, 2 solid with a surface, 3 needs a surface at that square, 4 clearance, 5 overlay.

- Solid and overlay squares (1, 2, 5) never overlap.
- Every "needs a surface" square lies on a room surface or on another piece's surface.
- Clearance may overlap furniture but may not leave the room.
- **Furniture must be placeable one piece at a time.** Without this rule, a chandelier can hang from a table that stands on a couch that stands on the chandelier. The full-catalogue simulation exposed this; the owner's own furniture did not.

## Approaches

| | Approach | For | Against |
|---|---|---|---|
| A | **Exact solver (OR-Tools CP-SAT) in a separate program. Chosen by the owner.** | Best results; can prove "best possible"; a solver crash cannot take the game down | Download grows from 0.25 MB to about 21 MB; uses up to half the CPU |
| B | Better remove-and-refill search inside the mod | Small and quick | 82 of 83 on the owner's attic in 5 s; can never prove a result |
| C | Exact solver inside the game process | No second program | A crash or memory problem takes the game down |

B's search still has a use. It gives the exact solver a starting layout and gives the panel a result within seconds.

## Measurements

These come from a throwaway prototype on the owner's 24-thread PC, using 6-9 solver threads and usually two or three runs at once. Goal "low" is the goal above. "Breed" is Comfort 2 or more, Health 0 or more, and Stimulation as high as possible. "Floor" is a plain 16x7 room whose border is assumed to be surface.

| Furniture | Room, goal | Quick start (5-6 s) | Result | Upper bound | Time |
|---|---|---|---|---|---|
| Owner's | attic, low | 82 | **83, proven** | 83 | 27 s |
| Owner's | floor, low | 74 | **75, proven** | 75 | 25 s |
| Every piece x1 | attic, low | 117 | **117, proven** | 117 | 52 s |
| Every piece x1 | floor, low | 100 | 102 | 104 | 66 s, limit |
| Every piece x2 | attic, low | 145 | 148 | 153 | 66 s, limit |
| Every piece x2 | floor, low | 123 | 127 | 128 | 66 s, limit |
| Every piece x3 | attic, low | 159 | **161, proven** | 161 | 40 s |
| Every piece x3 | floor, low | 136 | **136, proven** | 136 | 34 s |
| Every piece x1 + 1 rare | attic, low | 240 | 240 | 406 | 66 s, limit |
| Every piece x1 | attic, breed | 129 | 138 | 170 | 66 s, limit |
| Every piece x2 | floor, breed | 135 | 151 | 174 | 66 s, limit |

- Correction: the owner's quick start figures were first given as 63 and 70, and approach B as 61-64. Those were scores with 20 points taken off per missed target, not Appeal. The figures above are from the finished quick start, checked separately. The owner chose approach A before this correction.
- Every layout in the table could be placed piece by piece.
- The first two rows used an earlier, stricter version of the no-loops rule. With the current rule the attic was proven at 83 in 49 s on 7 threads; another run, on 6 threads, had reached 81 when it stopped at 50 s. The current rule has not yet proved the floor room's 75.
- Very large collections, especially with rares, may not be proven within the time limit. The panel then says "best found".

## Design

### Solver program

`AutoFurnitureSolver.exe`, a C++ program built with Visual Studio's compiler against the official OR-Tools 9.15 package (Apache-2.0, checked by SHA-256). It has no knowledge of the game or saves. It reads one problem as text from standard input and writes lines of text to standard output.

1. **Quick start, 5 s:** repeatedly remove the furniture in a small area, refill it, and keep good results. It starts from the current layout, so the result is never worse than what the player has.
2. **Exact search:** one yes/no variable for each kind of piece, position and mirroring. Identical pieces share variables, with a limit on how many are used. One shared variable per square says whether a surface is there; without it, setup took over 40 s in the full-catalogue test.
3. **No loops:** a piece whose own surface is level with or below the point it hangs from is a "hanging" piece. A surface is marked if it depends on a hanging piece attached to other furniture. A hanging piece may not attach to a marked surface. This also rules out a rare valid case, a chain of two such hanging pieces, so "best possible" means best without such chains **(my call)**.

### Goals

- A lowered stat must reach 0 or below, or Max if one is set.
- A raised stat's Min, if set, is a target. Its Max is a hard limit, as now.
- A lowered stat's Min stays a hard floor, as now.
- Meeting targets comes first. Then the total of the raised stats is made as high as possible. This replaces the rule that favours the stat with the smallest gain **(my call)**.
- If only lowered stats are selected, their total is made as low as possible **(my call)**.
- Pinned furniture and food boxes behave as now. Special-effect pieces, when enabled, are added to free space afterwards, as now.

### Mod and solver together

- The mod starts the solver hidden, at below-normal priority, using half the PC's threads and at least two.
- Windows is told to end the solver when the game ends, however the game ends (a job object with kill-on-close).
- The game never waits for the solver. A background thread reads its messages.
- The solver reports at least four times a second: phase, best stats, upper bound. Each better layout is sent complete.
- The mod checks every received layout with its own rule code before showing it. Apply keeps its existing checks and rollback.
- The search stops after 2 minutes. If nothing arrives for 10 s, the mod ends the solver and says so.

### What the game does during a search

The old search took 1.2 s, so the mod could cancel it whenever anything changed. A search of up to 2 minutes needs a rule for each case. All of this section is **(my call)**.

| What happens | What the mod does |
|---|---|
| Game keeps running normally | Nothing waits on the solver. Messages are read, and layouts checked, on a background thread |
| Player clicks or types in the room | Already blocked by the open panel. During a search the panel itself accepts only Stop and close (X or Esc), so a stray click cannot lose the search |
| Pause menu or another screen covers the panel | The panel hides, the search continues, and the panel returns with current progress. Today this cancels the search |
| Player switches windows or minimises the game | The search continues. If the game stops updating the panel, the result waits for the player |
| Player closes the panel, leaves furniture mode or changes scene | The search ends at once |
| Player leaves the house, so the panel gets no updates | The search ends after 10 s without a panel update while the game is the active window |
| Furniture changes anyway, such as by controller or a cat | Checked once a second. The search ends with "Furniture changed. Calculate again." |
| Game closes or crashes | Windows ends the solver with it |
| PC sleeps | Sleep does not count towards the 2 minutes or the 10 s limits |
| Memory runs short | The solver may use 4 GB or half the free memory, whichever is less. If it runs out, the best layout so far is kept |

Measured peak memory was 0.7 GB with the owner's furniture and about 2.7 GB with the full catalogue.

It is not known whether Mewgenics keeps updating while minimised or paused. The rules above work either way, and the in-game test checks both.

### Panel and loading indicators

    Finding a first layout... 0:03
    Searching 0:18. Best so far: Appeal 81. At most 88 is possible.
    [      ####                              ]        [ Stop ]

    Done in 0:31. Appeal 83 is the best possible.
    Stopped at 2:00. Best found: Appeal 102. At most 104 is possible.
    Your current layout is already the best possible.
    The solver stopped responding. The best layout so far is kept.
    The solver closed early. The best layout so far is kept.
    The solver could not start. Reinstall the mod or check your antivirus.

- **Clock:** counts up every second.
- **Moving bar:** a block that moves only when the solver reports in, so movement proves the solver is alive. It does not show percent done, because that cannot be known.
- **Waiting:** after 2 s of silence the bar stops and the text says "Waiting for the solver...". After 10 s the mod ends the solver.
- **Best found column:** updates as better layouts arrive.
- **Calculate** becomes **Stop** during a search. Apply, Undo, Pins, Clear and Return are greyed out until it ends.
- With several raised stats the text says "Total" instead of a stat name.

New text goes through `translations.csv` in all ten languages.

### Removed

From `solver.h`: the old search, its scoring and its gap fill (`af_start`, `af_step`, `af_compare`, `af_keep`, `af_fill_gaps` and helpers nothing else uses). From `planner.h`: `search_worker` and its 1.2 s budget. Their tests go too. The rule code used for checking stays. There is no fallback to the old search if the solver cannot start.

### Packaging

The solver, nine OR-Tools libraries and their licence notices are added to the package. The Visual C++ runtime is included from Visual Studio's redistributable folder. OR-Tools binaries are downloaded and checked by the build, never committed.

## Tests

1. **Full catalogue.** A script reads the player's installed game files and generates rooms with one, two and three copies of every ordinary piece, and one normal plus one rare. The game's data is not committed. Layouts must be placeable piece by piece, and results must not fall below the measured values by more than 3.
2. **Owner's furniture.** The repo gets a list of piece names, rarity and counts, with no save data. The attic must reach 83 and the floor room 75 within 2 minutes.
3. **Small rooms by brute force.** Tiny random rooms are solved by trying everything; the solver must agree. This includes a floating-loop case and a chain of hanging pieces.
4. **Goals.** Min, Max, lowered-only, unreachable targets, pins, and a current layout that is already the best.
5. **Failures.** Kill the solver, freeze it, send garbage, press Stop, close the panel, stop panel updates, use up its memory, end the game process. The host must carry on and no solver may be left running.
6. **In the game.** The owner runs the attic goal once and checks the indicators, smoothness, pausing, switching windows, Apply and Undo.

Tests 3-5 run on every build. Tests 1 and 2 take minutes and run before a release.

## Left to the builder

The exact text format, solver settings, file split and test harness.
