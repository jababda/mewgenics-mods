"""Simulate owning the whole furniture catalogue, and the owner's furniture, and check the search.

Usage: python -B test_catalogue.py [--game <folder>]

Without --game only the quick checks of the rules and of owned.csv run. With it, the search is
also run on rooms built from the game's furniture; build build/run_problem.exe first
(search/build_search.py). The placement rules below are written from the design document, not
from rules.h, so that a mistake in the search's rules cannot hide itself.
"""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys
import unittest

import catalogue

RUNNER = catalogue.ROOT / "build/run_problem.exe"
WORK = catalogue.ROOT / "build/catalogue"
SECONDS = 5  # the mod's search time
GAME = None

# Room squares: 0 free, 1 solid, 2 surface, 5 overlay; 6 and 8 are outside, 7 is for cats only.
TAKEN = {1, 2, 5}
OUTSIDE = {6, 7, 8}


def room_squares(cells, x, y, sx):
    """Where a piece's squares land; sx is -1 when the piece is mirrored."""
    return [(x + dx * sx, y + dy, value) for dx, dy, value in cells]


def placing_problem(grid, cells, x, y, sx):
    """Why a piece cannot be placed here now, or None. grid[y][x], bottom row first."""
    squares = room_squares(cells, x, y, sx)
    for cx, cy, _ in squares:
        if not (0 <= cy < len(grid) and 0 <= cx < len(grid[0])) or grid[cy][cx] in OUTSIDE:
            return "out of the room"
    for cx, cy, value in squares:
        # Squares 1, 2 and 5 take up room; 3 needs a surface; 4 is clearance and may overlap.
        if value in TAKEN and grid[cy][cx] in TAKEN:
            return "overlap"
        if value == 3 and grid[cy][cx] != 2:
            return "no surface"
    return None


def replay(grid, base, pieces, placements):
    """Place (index, x, y, sx) one at a time, in order, as the game would have to.

    Returns the room's five stats, added up here, and a list of everything wrong."""
    grid = [list(row) for row in grid]
    stats, problems, used = list(base), [], set()
    for index, x, y, sx in placements:
        piece = pieces[index]
        if index in used:
            problems.append(f"{piece.name}: piece {index} used twice")
        used.add(index)
        if sx not in (1, -1):
            problems.append(f"{piece.name}: bad direction {sx}")
        why = placing_problem(grid, piece.cells, x, y, sx)
        if why:
            problems.append(f"{piece.name} at {x} {y} {sx}: {why}")
            continue
        for cx, cy, value in room_squares(piece.cells, x, y, sx):
            if value in TAKEN:
                grid[cy][cx] = value
        stats = [total + stat for total, stat in zip(stats, piece.stats)]
    return stats, problems


def overused(pieces, placements, owned):
    """Names placed more often than owned. owned counts (name, rare)."""
    placed = Counter((pieces[index].name, pieces[index].rare) for index, *_ in placements)
    return sorted(placed - owned)


def piece(*cells, name="test", stats=(0, 0, 0, 0, 1)):
    return catalogue.Piece(name, False, stats, False, cells)


class RuleChecks(unittest.TestCase):
    """Tiny rooms, no game needed."""

    def setUp(self):
        self.grid = catalogue.plain_room(4, 3)  # free squares x 1..4, y 1..3
        self.block = piece((0, 0, 1))
        self.table = piece((0, 0, 2), (0, -1, 3))  # has a surface, stands on one

    def problems(self, pieces, placements, grid=None):
        return replay(grid or self.grid, [0] * 5, pieces, placements)[1]

    def test_stacking_adds_up_stats(self):
        stats, problems = replay(self.grid, [1, 1, 0, 0, 1], [self.table, self.table],
                                 [(0, 1, 1, 1), (1, 1, 2, 1)])
        self.assertEqual((stats, problems), ([1, 1, 0, 0, 3], []))

    def test_overlap(self):
        self.assertIn("overlap", self.problems([self.block, self.block], [(0, 1, 1, 1), (1, 1, 1, 1)])[0])
        self.assertIn("overlap", self.problems([self.block], [(0, 0, 0, 1)])[0])  # the border

    def test_missing_surface(self):
        self.assertIn("no surface", self.problems([self.table], [(0, 1, 2, 1)])[0])

    def test_floating_loop(self):
        # Each piece needs a surface that only the other one has, so neither can go first.
        hook = piece((0, 0, 2), (1, 0, 3))
        for order in ([(0, 1, 2, 1), (1, 2, 2, -1)], [(1, 2, 2, -1), (0, 1, 2, 1)]):
            self.assertIn("no surface", self.problems([hook, hook], order)[0])

    def test_out_of_the_room(self):
        self.assertIn("out of the room", self.problems([self.block], [(0, -1, 1, 1)])[0])
        wide = piece((0, 0, 1), (1, 0, 1))
        self.assertIn("out of the room", self.problems([wide], [(0, 0, 1, -1)])[0])
        for value in (6, 7, 8):
            self.grid[1][1] = value
            self.assertIn("out of the room", self.problems([self.block], [(0, 1, 1, 1)])[0])

    def test_clearance(self):
        lamp = piece((0, 0, 1), (1, 0, 4))
        # Furniture may stand in clearance, and clearance may cover furniture or a surface.
        self.assertEqual(self.problems([lamp, self.block], [(0, 1, 1, 1), (1, 2, 1, 1)]), [])
        self.assertEqual(self.problems([self.block, lamp], [(0, 2, 1, 1), (1, 1, 1, 1)]), [])
        self.assertEqual(self.problems([lamp], [(0, 4, 1, 1)]), [])
        self.assertIn("out of the room", self.problems([lamp], [(0, 5, 1, 1)])[0])

    def test_used_twice_or_more_than_owned(self):
        pieces = [self.block, self.block]
        self.assertIn("used twice", self.problems(pieces, [(0, 1, 1, 1), (0, 2, 1, 1)])[0])
        placements = [(0, 1, 1, 1), (1, 2, 1, 1)]
        self.assertEqual(overused(pieces, placements, Counter({("test", False): 2})), [])
        self.assertEqual(overused(pieces, placements, Counter({("test", False): 1})), [("test", False)])


class OwnedChecks(unittest.TestCase):
    def test_reads_owned_furniture(self):
        owned = catalogue.read_owned()
        self.assertEqual(sum(owned.values()), 262)
        self.assertEqual(len(owned), 218)
        self.assertEqual(owned[("ceiling_discoball", True)], 1)
        self.assertEqual(owned[("ceiling_fan", False)], 2)
        self.assertTrue(all(count >= 1 for count in owned.values()))


# label, furniture, room, goal, threads, the total the search must reach. The breed totals are
# the first measured ones (170 both) less 5.
ROWS = [
    ("owned", "owned", "attic", "low", 8, 80),
    ("owned", "owned", "attic", "low", 2, 77),
    ("owned", "owned", "floor", "low", 8, 72),
    ("x1", 1, "attic", "low", 8, 113),
    ("x2", 2, "attic", "low", 8, 142),
    ("x2", 2, "floor", "low", 8, 121),
    ("x3", 3, "attic", "low", 8, 155),
    ("x1", 1, "attic", "breed", 8, 165),
    ("x2", 2, "floor", "breed", 8, 165),
]


def inventory(furniture):
    """How many of each (name, rare) the player has."""
    if furniture == "owned":
        return catalogue.read_owned()
    return Counter({(name, False): furniture for name in catalogue.ordinary_names(GAME)})


def run_row(row):
    label, furniture, room, goal, threads, _ = row
    owned = inventory(furniture)
    names = list(owned.elements())
    pieces = [catalogue.piece(GAME, name, rare) for name, rare in names]
    path = WORK / f"{label}-{room}-{goal}-{threads}.txt"
    path.write_text(catalogue.problem_text(GAME, names, room, goal, threads, SECONDS), encoding="ascii")
    result = subprocess.run([str(RUNNER), str(path)], capture_output=True, text=True, timeout=SECONDS + 60)
    lines = result.stdout.split("\n")
    if result.returncode or "done" not in lines:
        raise RuntimeError(f"run_problem failed on {path.name}: {result.stdout[-200:]}{result.stderr}")
    placements = [tuple(map(int, line.split())) for line in lines[:lines.index("done")]]
    grid, base = catalogue.room(GAME, room)
    stats, problems = replay(grid, base, pieces, placements)
    problems += [f"placed more often than owned: {name}" for name in overused(pieces, placements, owned)]
    return stats, len(placements), len(pieces), problems


class CatalogueChecks(unittest.TestCase):
    def test_search_on_full_rooms(self):
        if GAME is None:
            self.skipTest("needs --game")
        self.assertTrue(RUNNER.is_file(), "build it first with search/build_search.py")
        WORK.mkdir(parents=True, exist_ok=True)
        # Two searches of at most 8 threads each, so never more than 16 at once.
        with ThreadPoolExecutor(2) as pool:
            results = list(pool.map(run_row, ROWS))
        print("\nfurniture room  goal  threads  Com Sti Hea Mut App  total  need  placed", flush=True)
        for row, (stats, placed, count, problems) in zip(ROWS, results):
            label, _, room, goal, threads, need = row
            selected, lower, targets, minimum = catalogue.GOALS[goal]
            raised = sum(stats[i] for i in range(5) if selected >> i & 1 and not lower >> i & 1)
            print(f"{label:9} {room:5} {goal:5} {threads:7}  " + " ".join(f"{v:3}" for v in stats)
                  + f"  {raised:5}  {need:4}  {placed}/{count}", flush=True)
            with self.subTest(label=label, room=room, goal=goal, threads=threads):
                self.assertEqual(problems, [])
                for i in range(5):
                    if lower >> i & 1:
                        self.assertLessEqual(stats[i], 0, f"lowered stat {i}")
                    if targets >> i & 1:
                        self.assertGreaterEqual(stats[i], minimum[i], f"target of stat {i}")
                self.assertGreaterEqual(raised, need)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--game", type=Path)
    args, rest = parser.parse_known_args()
    GAME = args.game
    unittest.main(argv=[sys.argv[0], *rest])
