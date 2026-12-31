# Auto Furniture Exact Solver Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace Auto Furniture's 1.2 s search with an exact solver in a separate program, with live progress and safe behaviour while the game runs.

**Architecture:** `AutoFurnitureSolver.exe` reads a room problem on stdin and streams progress lines on stdout. The mod runs it through `search_host.h`, which owns the process, a reader thread and a small state snapshot. The game thread only copies that snapshot each frame.

**Tech Stack:** C (Zig 0.15.2) for the mod, C++20 (Visual Studio 2026, `cl`) and OR-Tools 9.15 CP-SAT for the solver, Python 3 for build and tests.

**Spec:** `docs/superpowers/specs/2026-12-31-auto-furniture-exact-solver-design.md`

## Global Constraints

- All paths below are relative to `auto-furniture/` unless they start with `docs/`.
- OR-Tools package: `or-tools_x64_VisualStudio2022_cpp_v9.15.6755.zip`, SHA-256 `43429c741641c8b495ee77e44ea00f0f4524519495fd2edaf929003aa2b2ea30`. Download into ignored `build/`; never commit it.
- Solver limits: 120 s in total, 5 s quick start, half the logical processors but at least 2, below-normal priority, memory `min(4 GB, half of available physical memory)`.
- Silence limits: "Waiting" after 2 s, end the solver after 10 s. No panel update for 10 s while the game is the foreground window ends the search. These clocks use `QueryUnbiasedInterruptTime`, which excludes sleep.
- The game thread never waits: no blocking read, join or `WaitForSingleObject` with a non-zero timeout.
- Pieces are only mirrored left to right (`sx` 1 or -1, `sy` always 1).
- Never commit game data or save data. `test_data/owned.csv` holds only name, rare flag and count.
- Repo style for the mod: C headers included by `native.c`, `-Wall -Wextra -Werror`.
- Commit messages end with the attribution lines in force for the session.

## File Structure

| File | Responsibility |
|---|---|
| `rules.h` (renamed from `solver.h`) | Problem types and game placement rules. Shared by mod and solver |
| `solver/problem.h/.cc` | Read a problem, write messages |
| `solver/goal.h/.cc` | Turn stats into shortfall and total |
| `solver/quick.h/.cc` | Quick start search |
| `solver/exact.h/.cc` | CP-SAT model |
| `solver/main.cc` | Runs the phases, ticks, handles stop |
| `solver/test_solver.cc` | Solver tests, brute force included |
| `solver/build_solver.py` | Fetch OR-Tools, find Visual Studio, compile, collect libraries |
| `search_host.h` | Start, watch and end the solver from the mod |
| `fake_solver.c`, `test_host.c` | Failure tests for the host |
| `catalogue.py`, `test_catalogue.py`, `test_data/owned.csv` | Full-catalogue and owner's-furniture tests |
| `planner.h`, `ui.h`, `native.c`, `assets.py`, `translations.csv` | Changed to use the host and show progress |

## Protocol `AF1`

Input, one line each. `<bits>` are the `AFProblem` masks:

    AF1
    limits <threads> <seconds> <quick_seconds>
    grid <width> <height>
    <width numbers>                       (height lines, bottom row first)
    base <5 numbers>
    goal <selected bits> <lower bits> <targets bits> <caps bits>
    min <5 numbers>
    max <5 numbers>
    pieces <n>
    <utility> <5 stats> <used> <x> <y> <sx> <cell count> <x y value>...   (n lines)
    end

Standard input stays open after `end`. A `stop` line, or end of file, stops the search.

Output:

    phase quick | phase exact
    tick <milliseconds>
    layout <shortfall> <total> <k> <index x y sx>...      (k placed pieces, in placing order)
    bound <total>                                         (only once shortfall is 0)
    done optimal | done limit | done stopped | done error <words>

## Review Focus

1. The current layout already breaks the goal and no layout can meet it: show the closest layout with targets unmet, not an error (Task 3).
2. The player owns nothing movable, or everything is pinned: finish at once with the current layout (Task 4).
3. The room name, install folder or user name contains spaces or non-English letters: the solver still starts (Task 5).
4. The player presses Calculate again straight after Stop or closing the panel: old messages never reach the new search (Task 5).
5. The pause menu opens as the search finishes: the finished result is shown on return and can be applied (Task 6).

---

### Task 1: Solver program, protocol and goals

**Files:**
- Rename: `solver.h` to `rules.h`; update includes in `planner.h` and `test_solver.c`. No behaviour change yet
- Create: `solver/problem.h`, `solver/problem.cc`, `solver/goal.h`, `solver/goal.cc`, `solver/main.cc`, `solver/test_solver.cc`, `solver/build_solver.py`

**Interfaces:**
- Produces:
  - `struct Problem { AFProblem rules; AFLayout current; int threads; double seconds, quick_seconds; };`
  - `bool read_problem(std::istream&, Problem&, std::string& error);`
  - `struct Score { int shortfall, total; bool better(const Score&) const; };` Lower shortfall wins, then higher total
  - `Score score(const AFProblem&, const double stats[AF_STATS]);`
  - `struct Placed { int index, x, y, sx; }; using Layout = std::vector<Placed>;`
  - `python solver/build_solver.py [--test]` writes `build/solver/AutoFurnitureSolver.exe`, its libraries and `test_solver.exe`

- [ ] **Step 1: Write failing tests** in `solver/test_solver.cc` (plain `CHECK` macro that prints the line and exits 1):
  - `goal_lowered_defaults_to_zero`: Comfort lowered, no Max: stats 3 give shortfall 3; 0 and -4 give 0
  - `goal_lowered_max`: Max -5: stats -3 give shortfall 2
  - `goal_raised_min_is_target`: Min 10: stats 7 give shortfall 3, total 7
  - `goal_total`: raised Appeal 20 and Health 3 give total 23; lowered-only Comfort -4 and Health -2 give total 6
  - `goal_limits`: raised above Max, or lowered below Min, is not allowed. `bool allowed(const AFProblem&, const double[AF_STATS])` returns false
  - `read_round_trip`: a two-piece problem parses to the same values; missing `end`, wrong header, 65-wide grid, cell value 6 and a non-whole stat each return false with a message
- [ ] **Step 2: Write `build_solver.py`.** Download and verify the package if absent, find Visual Studio with `vswhere.exe` in `%ProgramFiles(x86)%/Microsoft Visual Studio/Installer`, call `vcvars64.bat`. Flags the prototype proved: `/std:c++20 /O2 /EHsc /MD /bigobj /DNOMINMAX /DOR_PROTO_DLL=__declspec(dllimport) /DPROTOBUF_USE_DLLS /DABSL_CONSUME_DLL`, libraries `ortools.lib libprotobuf.lib abseil_dll.lib`. Copy `ortools, libprotobuf, re2, highs, libscip, abseil_dll, zlib1, bz2, libutf8_validity` DLLs and `msvcp140, vcruntime140, vcruntime140_1` from the Visual Studio `VC/Redist` folder beside the program.
- [ ] **Step 3: Run** `python -B solver/build_solver.py --test`. Expected: tests fail.
- [ ] **Step 4: Implement** `problem.cc` and `goal.cc`, and a `main.cc` that prints `done error <words>` on bad input.
- [ ] **Step 5: Run again.** Expected: all pass. Also run the existing `test_solver.c` command from `DEVELOPMENT.md`; expected: pass, unchanged.
- [ ] **Step 6: Commit.**

### Task 2: Quick start

**Files:** Create `solver/quick.h`, `solver/quick.cc`. Modify `solver/test_solver.cc`.

**Interfaces:**
- Consumes: Task 1 types, `af_fits`, `af_stamp`, `af_rebuild` from `rules.h`
- Produces: `Layout quick_search(const Problem&, const std::atomic<bool>& stop, const std::function<void(const Layout&, Score)>& found);` `found` is called for each improvement, from one thread at a time. Every layout is in placing order and `allowed`

Approach: one independent search per thread. Each round removes pieces within a random box, re-places the rest in order, then refills in random-weighted value-per-area order over two passes. Worse results are accepted with a falling chance. Start from the current layout. Refill has one weight per lowered stat, drawn each round.

- [ ] **Step 1: Write failing tests:**
  - `quick_never_worse`: a room whose current layout is already best returns a score not worse than it
  - `quick_valid`: 20 random small rooms; every reported layout re-places in order through `af_fits`
  - `quick_stops`: `stop` set after 50 ms returns within 250 ms
  - `quick_starts_over_limit`: a current layout with a raised stat above Max returns an allowed layout
- [ ] **Step 2: Run; expect failure. Step 3: Implement. Step 4: Run; expect pass. Step 5: Commit.**

### Task 3: Exact model

**Files:** Create `solver/exact.h`, `solver/exact.cc`. Modify `solver/test_solver.cc`.

**Interfaces:**
- Consumes: Tasks 1 and 2
- Produces: `enum class End { Optimal, Limit, Stopped }; End exact_search(const Problem&, const Layout& start, double seconds, const std::atomic<bool>& stop, found, const std::function<void(int total)>& bound);` with `found` as in Task 2

Model, all decided:
- Pieces with identical cells, stats and utility flag form a kind. One yes/no variable per kind, position and mirroring; duplicates from symmetric shapes dropped; sum per kind at most the number owned.
- At most one of cell values 1, 2, 5 per square.
- One "surface here" variable per square: exactly one of {pieces putting a 2 there, not surface}. A piece's 3-cell implies it, unless the room square is 2.
- A piece is hanging when its lowest 2-cell is at or below its highest 3-cell. One "marked" variable per surface square. For a 3-cell not on a room surface: a hanging piece forbids a mark there and marks all its own 2-cells; any other piece passes the mark from that square to all its 2-cells.
- Objective: maximise `total - 10000 * shortfall`, with limits from `allowed` as hard constraints. Report `bound` only when the best shortfall is 0.
- Hint every variable from `start`, including surface and mark variables. If `start` contains a chain of hanging pieces, hint without it but keep it as the best layout.
- Solutions are sorted into placing order before `found`. If a layout cannot be ordered, drop it and return `End::Limit`, never `Optimal`.
- `End::Optimal` also requires that the result is at least as good as `start`; otherwise keep `start` and return `End::Limit`.

- [ ] **Step 1: Write failing tests:**
  - `exact_matches_brute_force`: 60 seeded rooms up to 5x4 with up to 4 pieces of up to 4 cells, random goals; brute force tries every placing order without hanging chains; scores must be equal
  - `exact_no_floating_loop`: table, couch and chandelier that can only all fit as a loop; result places fewer pieces and re-places in order
  - `exact_hanging_from_furniture`: one hanging piece on a table that rests on the floor is allowed
  - `exact_unreachable_target`: Comfort must be 0 or below, only +1 pieces pinned into base 2; returns shortfall 2, no error, no bound
  - `exact_copies`: owning two of a piece places two, never three
- [ ] **Step 2: Run; expect failure. Step 3: Implement. Step 4: Run; expect pass in under 60 s. Step 5: Commit.**

### Task 4: Solver main loop

**Files:** Modify `solver/main.cc`. Create `solver/test_program.py`.

**Interfaces:** Produces the `AF1` behaviour above, used by Tasks 5 and 8.

- A ticker thread writes `tick` every 250 ms. All output goes through one mutex and is flushed per line.
- An input thread sets `stop` on `stop` or end of file.
- Before each `layout`, utility pieces not yet placed are added to free space if the score does not get worse, only for pieces with the utility flag.
- `bad_alloc` or any other exception ends with `done error out of memory` or `done error solver failed`. Exit code 0 whenever `done` was written.

- [ ] **Step 1: Write failing tests** in `test_program.py` (`unittest`, using a small room text): `test_order` (`phase quick`, layouts that only improve, `done optimal`), `test_ticks` (gap never above 1 s in a 6 s run), `test_stop` and `test_closed_input` (exit within 2 s with `done stopped`), `test_nothing_movable` (`pieces 0` gives an empty layout and `done optimal` within 2 s), `test_bad_input` (`done error`), `test_time_limit` (`limits 2 3 1` ends within 5 s).
- [ ] **Step 2: Run; expect failure. Step 3: Implement. Step 4: Run; expect pass. Step 5: Commit.**

### Task 5: Search host in the mod

**Files:** Create `search_host.h`, `fake_solver.c`, `test_host.c`. Modify `build.py` to build and run them.

**Interfaces:**
- Consumes: `AF1`, `rules.h`
- Produces:

```c
enum {SH_IDLE,SH_QUICK,SH_EXACT,SH_DONE};
enum {SH_NONE,SH_OPTIMAL,SH_LIMIT,SH_STOPPED,SH_SILENT,SH_CLOSED,SH_NO_START};
typedef struct {
    int state,end,has_layout,has_bound,waiting;
    unsigned elapsed_seconds,ticks,layouts;   /* layouts: count, so the UI can spot a new one */
    int shortfall,total,bound;
    AFLayout best;
} SearchView;
static int search_begin(const wchar_t* program,const AFProblem* p,const AFLayout* current,unsigned seconds);
static void search_stop(void);      /* keep the best layout */
static void search_abandon(void);   /* drop everything */
static void search_frame(void);     /* the game thread calls this every panel update */
static int search_view(SearchView* out); /* copies under a short lock; returns 1 while running */
```

Decisions:
- One heap `Session` per search, owned by its reader thread. The game thread holds a pointer and a session number; an abandoned session frees itself, so its messages cannot reach a later one.
- Start with `CreateProcessW` (program path quoted), `CREATE_NO_WINDOW|CREATE_SUSPENDED|BELOW_NORMAL_PRIORITY_CLASS`, a handle list containing only the solver's pipe ends, and a job object with `KILL_ON_JOB_CLOSE` and the memory limit. Assign the job, then resume. Process creation and writing the problem happen on the session's thread.
- The session thread checks each layout with `af_rebuild` on its own copy, requires indexes to be in range and unused, and ignores a layout that fails, breaks a limit or does not improve. Reported score is recomputed, not trusted.
- `search_stop` sends `stop`; the solver has 2 s to finish before the job is ended. `search_abandon` ends the job at once.
- Lines over 64 KB or unknown words count as a failed solver (`SH_CLOSED`).
- The current layout is the first `best`, so there is always something to keep.

- [ ] **Step 1: Write `fake_solver.c`** with a mode chosen by its file name or `AF_FAKE` environment variable: `good`, `silent`, `slow_tick`, `garbage`, `bad_layout`, `crash`, `eat_memory`, `ignore_stop`, `flood`.
- [ ] **Step 2: Write failing tests** in `test_host.c`:
  - `good` reaches `SH_OPTIMAL` with the expected layout; `search_frame` and `search_view` each take under 1 ms at worst over 10,000 calls
  - `silent` sets `waiting` after 2 s, then `SH_SILENT` at 10 s, keeping the best layout
  - `crash`, `garbage`, `eat_memory` (limit lowered to 64 MB) give `SH_CLOSED`; `bad_layout` is ignored
  - `ignore_stop` is ended within 2.5 s of `search_stop`, giving `SH_STOPPED`
  - missing program gives `SH_NO_START`
  - no `search_frame` for the limit ends the search when the foreground check says active, and does not when it says inactive (limits and foreground check replaceable by the test)
  - abandon then begin at once 50 times: only the last search's layout appears, and no fake solver is left running
  - a program folder named `Möbel test 家` works
  - a parent process that is terminated mid-search leaves no solver running
- [ ] **Step 3: Run through `build.py`; expect failure. Step 4: Implement. Step 5: Run; expect pass. Step 6: Commit.**

### Task 6: Use it in the game, remove the old search

**Files:** Modify `planner.h`, `native.c`, `ui.h`, `rules.h`, `startup.h`, `test_solver.c`, `test_ui.c`.

**Interfaces:**
- Consumes: Task 5
- Produces: `static SearchView plan_view;` refreshed once per update; `static int plan_running(void);` `static const wchar_t* solver_path(void);`

Delete: `search_worker`, `search_stopped`, `poll_search`, `plan_worker`, `plan_cancel`, `AFSearch`, `af_start`, `af_step`, `af_keep`, `af_place`, `af_order`, `af_gain`, `af_compare`, `af_fill_gaps`, `af_fill_utilities`, their helpers and tests. Keep `af_valid_problem`, `af_fits`, `af_stamp`, `af_rebuild`, `af_fix_dependencies`, the bound parsing and limit checks. A lowered stat with no Max now has target 0 in `af_short_of_target`.

Behaviour:
- `solver_path` is `solver\AutoFurnitureSolver.exe` inside the asset folder that `startup.h` already identifies.
- `ui_update` splits "not live" in two. Covered or paused: hide the controls, keep the panel open and the search running. Furniture mode off, scene or owner changed: close and abandon.
- `update` calls `search_frame` every time, including while covered.
- Once a second during a search, capture the inventory and compare it with `plan_items`. A difference abandons the search with "Furniture changed. Calculate again." A failed capture is tried again next second, not treated as a change.
- `ui_available` allows only close (0) and Stop (18) during a search. Typing, Tab and focus are ignored. Escape closes the panel and abandons.
- `apply_plan` uses `plan_view.best`, then all its existing checks.

- [ ] **Step 1: Write failing tests** in `test_ui.c`:
  - during a search every panel target except 0 and 18 is unavailable, and a key press changes no bound
  - covered for 100 updates: search still running, controls hidden; uncovered: panel open again
  - search finishes while covered: after uncovering, result shown and Apply available
  - furniture mode off, or a new owner: search abandoned
  - one changed inventory entry ends the search within a second; an unreadable inventory does not
  - 600 updates during a search make at most 10 inventory captures
- [ ] **Step 2: Run; expect failure. Step 3: Implement and delete. Step 4: Run** `build.py`, `test_solver.exe`, `test_probe.py`; expect pass, and `git grep -nE "af_step|search_worker|AFSearch"` finds nothing. **Step 5: Commit.**

### Task 7: Loading indicators and text

**Files:** Modify `assets.py`, `ui.h`, `translations.csv`, `test_ui.c`.

**Interfaces:** Consumes `plan_view`, `plan_running()`.

- Bar: 24 sprites `bar0` to `bar23` in `AFPanel`, at x `18 + i*23.5`, y 509, 21.5 by 7, colour `CALCULATE_FILL`. A block of four is visible during a search. Its first segment is `plan_view.ticks % 24`, wrapping. No tick, no movement. Hidden otherwise.
- Button 18 shows Stop during a search, else Calculate.
- Text, keys prefixed `AUTO_FURNITURE_`, in all ten languages. Joined with a space where two apply:

| Key | English |
|---|---|
| `STOP` | Stop |
| `QUICK` | Finding a first layout... %1 |
| `SEARCH_BEST` | Searching %1. Best so far: %2. |
| `BOUND` | At most %1 is possible. |
| `WAITING` | Waiting for the solver... %1 |
| `PROVEN` | Done in %1. %2 is the best possible. |
| `LIMIT` | Stopped at %1. Best found: %2. |
| `ALREADY` | Your current layout is already the best possible. |
| `SILENT` | The solver stopped responding. The best layout so far is kept. |
| `CLOSED` | The solver closed early. The best layout so far is kept. |
| `NO_START` | The solver could not start. Reinstall the mod or check your antivirus. |
| `TOTAL` | Total |
| `LOWER_HINT` | Lowering this stat to 0 or below. Set Max to go lower. |

- `%2` is a stat name and value, such as `Appeal 83`; `Total 83` for several raised stats; for lowered-only goals the real, usually negative, sum. Time is `m:ss`. With a shortfall above 0, the existing "Some targets are still unmet." text replaces the bound.
- Delete the texts `SEARCHING`, `MIN_UNMET`, `COMPLETE` and the old lowered-stat hint if nothing else uses them.
- "Best found" column and change row show `plan_view.best` during a search as well.

- [ ] **Step 1: Write failing tests** in `test_ui.c`: exact English status for each state (18 s with 81 and bound 88 gives `Searching 0:18. Best so far: Appeal 81. At most 88 is possible.`); button text; bar position for ticks 0, 23 and 24; bar unchanged with no new tick; text fields rewritten only when a shown value changes (at most twice a second over 600 updates with a steady view). Python: every key in ten languages, and the longest status fits two 564-pixel lines, estimated from the installed font as `DEVELOPMENT.md` describes.
- [ ] **Step 2: Run; expect failure. Step 3: Implement. Step 4: Run; expect pass. Step 5: Commit.**

### Task 8: Full catalogue and owner's furniture

**Files:** Create `catalogue.py`, `test_catalogue.py`, `test_data/owned.csv` (`name,rare,count`).

**Interfaces:**
- Consumes: `AutoFurnitureSolver.exe`, protocol `AF1`
- Produces: `problem_text(game: Path, pieces: list[tuple[str, bool]], room: str, goal: str) -> str`, rooms `attic` and `floor`, goals `low` and `breed`. Reads the game's own data archive; writes only to `build/`

- [ ] **Step 1: Write tests** with `--game <folder>`; the checker re-places every layout in its own Python version of the rules, independent of `rules.h`:

| Pieces | Room, goal | Must reach |
|---|---|---|
| Owned | attic, low | 83 proven |
| Owned | floor, low | 75 proven |
| x1 | attic, low | 114 |
| x1 | floor, low | 99 |
| x2 | attic, low | 145 |
| x2 | floor, low | 124 |
| x3 | attic, low | 158 |
| x3 | floor, low | 133 |
| x1 + 1 rare | attic, low | 237 |
| x1 | attic, breed | 135 |
| x2 | floor, breed | 148 |

  Runs two at a time with a quarter of the processors each. `--quick` runs the two owned rows and x1 attic.
- [ ] **Step 2: Implement the reader and exporter; run `--quick`, then the full set.** Expected: all rows pass, no unplaceable pieces. If an owned row is not proven within 120 s, tune solver settings and record the change in the spec; do not lower the numbers.
- [ ] **Step 3: Commit.**

### Task 9: Package, document, try in the game

**Files:** Modify `package.py`, `build.py`, `README.md`, `DEVELOPMENT.md`, `THIRD_PARTY_NOTICES.md`, `VERSION` (`0.5.0`). Create `releases/0.5.0.md`.

- [ ] **Step 1: Write a failing packaging check:** the archive has the solver, nine OR-Tools DLLs, three runtime DLLs and licence texts for OR-Tools and each bundled library, all under `AutoFurniture/solver/`, and the unpacked solver runs a small room with only `System32` on the path.
- [ ] **Step 2: Implement; update the mapping counts in `package.py`.** Build the package; expect the check to pass and the size to be under 30 MB.
- [ ] **Step 3: Update the documents.** README: what the search does, time, CPU and memory use, antivirus note. DEVELOPMENT: new build and test commands; remove notes about the old search.
- [ ] **Step 4: Commit and push.**
- [ ] **Step 5: Import into Vortex** with `Vortex.exe --install-archive <zip>`; the owner enables and deploys it. No GitHub release without the owner's go-ahead.
- [ ] **Step 6: Owner's in-game check:** attic goal reaches 83; clock and bar move; the game stays smooth; pause during a search and return; switch windows during a search and return; minimise; Stop, then Apply, then Undo; close the panel and confirm in Task Manager that the solver is gone; leave the house during a search and confirm the same within about 10 s; quit the game during a search and confirm the same. Record what the game does when paused and minimised in the spec.
