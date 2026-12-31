# Auto Furniture Quick Search Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace Auto Furniture's 1.2 s search with a 5 s multi-threaded search inside the mod, with live progress.

**Architecture:** The C++ search in `search/` is compiled into `AutoFurniture.dll` by `zig c++` and reached through a small C interface, `search/search_api.h`. A background thread runs it. The game thread only copies a small snapshot each frame.

**Tech Stack:** C and C++20 with Zig 0.15.2, Python 3 for build and tests.

**Spec:** `docs/superpowers/specs/2026-12-31-auto-furniture-quick-search-design.md`

## Global Constraints

- Paths below are relative to `auto-furniture/` unless they start with `docs/`.
- One compiler: Zig 0.15.2, target `x86_64-windows-gnu`. C++ flags `-std=c++20 -O2 -Wall -Wextra -Werror`. Never add `auto-furniture/` itself as an include folder: its `VERSION` file hides the C++ header `<version>`.
- `std::jthread` is not available in this C++ library; use `std::thread` and join on every path.
- The DLL must not depend on any library file that does not come with Windows.
- Search time 5 s. Threads: half the logical processors, at least 1, at most 12, at `THREAD_PRIORITY_BELOW_NORMAL`.
- The game thread never waits for a search: no join, and locks held only to copy a snapshot.
- No C++ exception may leave the C interface or a thread.
- Pieces are only mirrored left to right (`sx` 1 or -1, `sy` always 1).
- Never commit game data or save data. `test_data/owned.csv` holds only name, rare flag and count.
- Mod C code keeps the repo's style: headers included by `native.c`, `-Wall -Wextra -Werror`.

## Review Focus

1. The player presses Calculate straight after Stop or closing the panel: nothing from the old search reaches the new one (Task 2).
2. No layout can meet the targets: show the closest one with targets unmet, not an error (Task 1).
3. Nothing movable, or everything pinned: finish at once with the current layout (Task 2).
4. The pause menu opens as the search finishes: the result is shown on return and can be applied (Task 3).
5. A PC with 2 or 4 CPU threads: the search still works and the game stays usable (Task 2, Task 5).

---

### Task 1: Trim to the quick search and fix its review findings

**Files:**
- Move: `solver/` to `search/`
- Delete: `search/main.cc`, `search/build_solver.py`
- Create: `search/run_problem.cc` (test tool), `search/build_search.py`
- Modify: `search/quick.*`, `search/placements.*`, `search/problem.*`, `search/test_solver.cc` renamed `search/test_search.cc`, `rules.h` comments that mention the solver

**Interfaces:**
- Produces:
  - `std::optional<Layout> quick_search(const Problem&, const std::atomic<bool>& stop, const std::function<void(const Layout&, Score)>& found, std::atomic<int>& progress);` `progress` goes from 0 to 1000 with elapsed time and is written by the search threads only
  - `Placements list_placements(const AFProblem&, const std::atomic<bool>& stop);`
  - `python search/build_search.py --zig <zig> [--test]` builds `build/test_search.exe` and `build/run_problem.exe`
  - `run_problem.exe <file>` reads the `AF1` text and prints one `index x y sx` line per placed piece in placing order, then `done`, or `none`

- [ ] **Step 1: Write failing tests:**
  - `stop_during_listing`: `stop` already set gives a return within 50 ms in a 64x64 room with 600 distinct kinds, with the current layout as the result
  - `stop_during_search`: same room, `stop` set after 200 ms, returns within 250 ms
  - `utility_added_last`: after the search, a utility piece that fits in free space is added; one that lowers any raised or unselected stat, raises a lowered stat or breaks a limit is not. This is the old `af_place` mode 1 rule
  - `progress_moves`: progress never falls and ends at 1000 unless stopped
  - `unreachable_target`: Comfort must be 0 or below with base 2 and only positive pieces: returns a layout with shortfall 2
- [ ] **Step 2: Make existing quick tests independent of machine speed.** `Problem` gets `int max_rounds` (0 means no limit) per thread; tests that check quality use a fixed round count and a generous time.
- [ ] **Step 3: Run; expect failure. Step 4: Implement.** Check `stop` between kinds while listing and between kinds while refilling. **Step 5: Run; expect pass, with Zig as the only compiler. Step 6: Commit.**

### Task 2: C interface and background search

**Files:** Create `search/search_api.h`, `search/search_api.cc`, `search/test_api.cc`. Modify `search/build_search.py`.

**Interfaces:**
- Consumes: Task 1
- Produces, usable from C:

```c
typedef struct {
    int running,has_layout,failed;   /* failed: out of memory or another error; the best layout is kept */
    int progress;                    /* 0 to 1000 */
    unsigned layouts;                /* counts new best layouts, so the panel can spot one */
    int shortfall,total;
    AFLayout best;                   /* checked with af_rebuild; stats and used filled in */
} AFSearchView;
int  af_search_begin(const AFProblem* problem,const AFLayout* current); /* 0 if it could not start */
void af_search_stop(void);      /* finish now, keep the best layout */
void af_search_abandon(void);   /* finish now, drop everything */
void af_search_view(AFSearchView* view);
```

Decisions:
- One shared session object per search, held by its thread and by the interface. Abandoning or beginning again lets go of the old one, which ends by itself. Its results can no longer be seen.
- `af_search_begin` copies the problem, starts one detached background thread and returns without waiting.
- `found` layouts are turned into `AFLayout` and checked with `af_rebuild` and `af_allowed` on the background thread. One that fails is ignored.
- If the current layout is allowed it is the first `best`.
- Every thread body and interface function catches all exceptions. If some search threads cannot start, the others carry on.

- [ ] **Step 1: Write failing tests** in `test_api.cc` (search time replaceable by the test): begin, view until finished, layout valid; stop keeps the best and ends within 250 ms; abandon hides everything at once; abandon and begin 50 times shows only the last search's layouts and leaves no thread running; nothing movable finishes within 100 ms; a thrown `bad_alloc` through a test hook sets `failed` and keeps the best; `af_search_begin`, `af_search_stop`, `af_search_abandon` and `af_search_view` each take under 20 ms at worst with 2,048 pieces while a search runs.
- [ ] **Step 2: Run; expect failure. Step 3: Implement. Step 4: Run; expect pass. Step 5: Commit.**

### Task 3: Use it in the mod, remove the old search

**Files:** Modify `build.py`, `planner.h`, `native.c`, `ui.h`, `rules.h`, `test_ui.c`. Delete `test_solver.c`; move its tests for kept rules into `search/test_search.cc`.

**Interfaces:**
- Consumes: Task 2
- Produces: `static AFSearchView plan_view;` refreshed once per update; `static int plan_running(void);`

Delete: `search_worker`, `search_stopped`, `poll_search`, `plan_worker`, `plan_cancel`, `AFSearch`, `af_start`, `af_step`, `af_keep`, `af_place`, `af_order`, `af_gain`, `af_compare`, `af_sort`, `af_fill_gaps`, `af_fill_utilities`, `af_stopped`, `af_random`, `af_rebuild_checked` (fold into `af_rebuild`), `af_within_caps` (use `af_allowed`) and `af_short_of_target` (use `af_shortfall`), and anything else left unused.

Behaviour:
- `build.py` compiles `native.c` as C and `search/*.cc` as C++, links one DLL with the C++ library built in, and strips it. Release and diagnostic builds both get it.
- A current layout with upside-down pieces: they are left out of the starting layout, as `af_start` does now.
- `ui_update` splits "not live" in two. Covered or paused: hide the controls, keep the panel open and the search running. Furniture mode off, or scene or owner changed: close and abandon.
- `ui_available` allows only close (0) and button 18 during a search. Typing, Tab and focus are ignored. Escape closes the panel and abandons.
- Button 18 during a search calls `af_search_stop`.
- `apply_plan` uses `plan_view.best`, then all its existing checks.
- When a search ends, log base stats, best stats, shortfall and total.

- [ ] **Step 1: Write failing tests** in `test_ui.c`: during a search every panel target except 0 and 18 is unavailable and a key press changes no bound; covered for 100 updates leaves the search running and controls hidden, and uncovering shows the panel; a search that finishes while covered can be applied after uncovering; furniture mode off, or a new owner, abandons; button 18 during a search stops it and keeps the result.
- [ ] **Step 2: Run; expect failure. Step 3: Implement and delete. Step 4: Run** `build.py`, `test_probe.py`, `test_launcher.py`, `build_search.py --test`; expect pass. `git grep -nE "af_step|search_worker|AFSearch |plan_worker"` finds nothing, and the DLL imports only Windows libraries. **Step 5: Commit.**

### Task 4: Loading indicators and text

**Files:** Modify `assets.py`, `ui.h`, `translations.csv`, `test_ui.c`, `test_probe.py` if it covers the layout.

**Interfaces:** Consumes `plan_view`, `plan_running()`.

- Bar: 24 sprites `bar0` to `bar23` in `AFPanel`, at x `18 + i*23.5`, y 509, 21.5 by 7, colour `BAR_FILL` (122,158,92) with the panel's ink colour as a 1-pixel frame around the whole bar. Segment `i` is visible when `progress * 24 > i * 1000`. The whole bar shows only during a search.
- Button 18 shows Stop during a search, else Calculate.
- Text, keys prefixed `AUTO_FURNITURE_`, in all ten languages:

| Key | English |
|---|---|
| `STOP` | Stop |
| `SEARCHING` (existing) | Searching... |
| `SEARCH_BEST` | Searching... Best so far: %1. |
| `FOUND` | Best layout found: %1. |
| `NO_BETTER` | No better layout found. Your current layout stays. |
| `SEARCH_FAILED` | The search ran into a problem. The best layout so far is kept. |
| `TOTAL` | Total |
| `LOWER_HINT` | Lowering this stat to 0 or below. Set Max to go lower. |

- `%1` is a stat name and value, such as `Appeal 82`; `Total 82` for several raised stats; for lowered-only goals the real sum of the lowered stats. With a shortfall above 0, the existing "Some targets are still unmet." text is used instead. With no allowed layout, the existing "No layout found within your limits..." text.
- "Best found" column and change row show `plan_view.best` during a search as well.
- Delete texts that nothing uses any more. Translate the two lowered-stat texts that are still English in every column.

- [ ] **Step 1: Write failing tests** in `test_ui.c`: exact English status for each state; button text; visible bar segments at progress 0, 1, 500 and 1000, and none when no search runs; text fields rewritten only when a shown value changes. Python: every key in ten languages, and the longest status fits two 564-pixel lines, estimated from the installed font as `DEVELOPMENT.md` describes.
- [ ] **Step 2: Run; expect failure. Step 3: Implement. Step 4: Run; expect pass. Step 5: Commit.**

### Task 5: Full catalogue and owner's furniture

**Files:** Create `catalogue.py`, `test_catalogue.py`, `test_data/owned.csv` (`name,rare,count`).

**Interfaces:**
- Consumes: `build/run_problem.exe`, `AF1` text
- Produces: `problem_text(game: Path, pieces: list[tuple[str, bool]], room: str, goal: str, threads: int, seconds: float) -> str`, rooms `attic` and `floor`, goals `low` and `breed`. Reads the game's own data archive; writes only to `build/`

- [ ] **Step 1: Write the test** with `--game <folder>`. Its checker re-places every layout with its own Python rules, not `rules.h`. Goal `low` rows must also have all four lowered stats at 0 or below:

| Pieces | Room, goal | Threads | Must reach |
|---|---|---|---|
| Owned | attic, low | 8 | 80 |
| Owned | attic, low | 2 | 77 |
| Owned | floor, low | 8 | 72 |
| x1 | attic, low | 8 | 113 |
| x2 | attic, low | 8 | 142 |
| x2 | floor, low | 8 | 121 |
| x3 | attic, low | 8 | 155 |
| x1 | attic, breed (Comfort at least 2, Health at least 0, Stimulation raised) | 8 | record it |
| x2 | floor, breed | 8 | record it |

  Two rows at a time; about 30 s in all. The game cannot express "breed" exactly, because a stat with a Min is also raised, so Comfort and Health count towards the total; print the stats and use the first result less 5 as the threshold.
- [ ] **Step 2: Implement and run.** Expected: every row passes with no unplaceable pieces. If a row fails, report it; do not lower a number.
- [ ] **Step 3: Commit.**

### Task 6: Package, document, try in the game

**Files:** Modify `package.py` if needed, `README.md`, `DEVELOPMENT.md`, `THIRD_PARTY_NOTICES.md`, `VERSION` (`0.5.0`). Create `releases/0.5.0.md`.

- [ ] **Step 1:** Notices: add the C++ library Zig builds in (LLVM libc++, libc++abi and libunwind, Apache-2.0 with LLVM exceptions; mingw-w64 winpthreads, MIT and BSD) with their licence texts from the Zig folder. The archive must stay under 2 MB.
- [ ] **Step 2:** README: what the search does, how lowered stats and several raised stats work, the 5 s wait. DEVELOPMENT: new build and test commands, paths without the old `mods/` prefix, notes about the old search removed.
- [ ] **Step 3:** Run every test, build the package, commit and push.
- [ ] **Step 4:** Import into Vortex with `Vortex.exe --install-archive <zip>`; the owner enables and deploys it. No GitHub release without the owner's go-ahead.
- [ ] **Step 5: Owner's in-game check:** attic goal reaches about 82; the bar fills; the game stays smooth; pause during a search and return; switch windows and return; Stop, Apply, Undo; close the panel mid-search and calculate again.
