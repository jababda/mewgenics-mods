"""Rooms full of real furniture, written as the search's AF1 text (see search/problem.h).

Furniture shapes, stats and the attic are read straight from the installed game's data archive,
which is only ever opened for reading. No game data is kept in the repository.
"""
from collections import Counter
import csv
from dataclasses import dataclass
from functools import lru_cache
from pathlib import Path
import re
import struct

ROOT = Path(__file__).resolve().parent
OWNED = ROOT / "test_data/owned.csv"

# The game's names, in the search's order. The panel calls Evolution "Mutation".
STATS = ("Comfort", "Stimulation", "Health", "Evolution", "Appeal")
# Effects that describe a piece and do nothing in a room.
LABELS = {"name", "desc", "set", "special", "can_be_rare", "removed"}
ALL = 0b11111
# name: (selected, lower, targets, minimum); bit 0 is Comfort ... bit 4 is Appeal.
GOALS = {
    # Comfort, Stimulation, Health and Mutation down to 0, Appeal as high as possible.
    "low": (ALL, 0b01111, 0, (0, 0, 0, 0, 0)),
    # Comfort at least 2, Health at least 0, Stimulation as high as possible. A stat with a Min
    # is also raised, so all three count towards the total.
    "breed": (0b00111, 0, 0b00101, (2, 0, 0, 0, 0)),
}


@dataclass(frozen=True)
class Piece:
    name: str
    rare: bool
    stats: tuple
    utility: bool  # does something in a room other than changing the five stats
    cells: tuple   # (x, y, value) squares


def read_archive(game, wanted):
    """The named files from the game's archive: a list of names and sizes, then the contents."""
    with open(Path(game) / "resources.gpak", "rb") as archive:
        def read(format):
            return struct.unpack(format, archive.read(struct.calcsize(format)))[0]

        entries = []
        for _ in range(read("<I")):
            name = archive.read(read("<H")).decode("utf-8")
            entries.append((name, read("<I")))
        offset, found = archive.tell(), {}
        for name, size in entries:
            if name in wanted:
                archive.seek(offset)
                found[name] = archive.read(size)
            offset += size
    missing = set(wanted) - set(found)
    if missing:
        raise ValueError(f"the game's archive has no {sorted(missing)}")
    return found


def text_of(data):
    """A .gon text file without its comments."""
    return re.sub(r"//[^\n]*", "", data.decode("utf-8-sig"))


def decode_shapes(data):
    """name -> squares. Each record is a name, a 4-byte header and 24 rows of 24 squares."""
    _, count = struct.unpack_from("<II", data)
    offset, shapes = 8, {}
    for _ in range(count):
        length = struct.unpack_from("<Q", data, offset)[0]
        offset += 8
        name = data[offset:offset + length].decode("utf-8")
        offset += length + 4
        squares = data[offset:offset + 576]
        offset += 576
        shapes[name] = tuple((i % 24, i // 24, value) for i, value in enumerate(squares) if value)
    if offset != len(data):
        raise ValueError("unknown furniture shape format")
    return shapes


def decode_effects(data):
    """name -> {effect: value as written}."""
    effects = {}
    for name, body in re.findall(r"(\S+)\s*\{([^{}]*)\}", text_of(data)):
        words = re.findall(r'"[^"]*"|\S+', body)
        effects[name] = dict(zip(words[::2], words[1::2]))
    return effects


def decode_attic(data):
    """The large attic's squares, bottom row first; the file lists the top row first."""
    text = text_of(data)
    block = re.search(r"built_in_collision\s*\[((?:\s*\[[\d\s]*\])+)\s*\]", text[text.index("LargeAttic"):])
    rows = [[int(value) for value in row.split()] for row in re.findall(r"\[([\d\s]*)\]", block[1])]
    return rows[::-1]


@lru_cache
def game_data(game):
    files = read_archive(game, ["data/furniture_info.data", "data/furniture_effects.gon", "data/house.gon"])
    return (decode_shapes(files["data/furniture_info.data"]),
            decode_effects(files["data/furniture_effects.gon"]),
            decode_attic(files["data/house.gon"]))


def piece(game, name, rare):
    """A piece with its stats, worked out as planner.h's metadata() does."""
    shapes, effects, _ = game_data(game)
    stats, utility, found = [0] * len(STATS), False, False
    for effect, text in effects[name].items():
        if effect in LABELS:
            continue
        found = True
        value = float(text)
        if effect in STATS:
            # AF1 takes whole numbers only; int() alone would silently drop a fraction.
            if not value.is_integer():
                raise ValueError(f"{name} has a fractional {effect}")
            stats[STATS.index(effect)] += int(value) * (2 if rare else 1)
        elif value:
            utility = True
    if not found:
        stats[0] = 2 if rare else 1
    return Piece(name, rare, tuple(stats), utility, shapes[name])


def ordinary_names(game):
    """Every piece a player can collect: not special and not removed from the game."""
    shapes, effects, _ = game_data(game)
    return sorted(name for name in shapes if not {"special", "removed"} & set(effects[name]))


def read_owned(path=OWNED):
    """How many of each (name, rare) the owner has."""
    with open(path, newline="", encoding="utf-8") as file:
        return Counter({(row["name"], bool(int(row["rare"]))): int(row["count"])
                        for row in csv.DictReader(file)})


def plain_room(width, height):
    """width x height free squares with a surface all round, bottom row first."""
    border = [2] * (width + 2)
    return [border, *([2] + [0] * width + [2] for _ in range(height)), border]


def room(game, name):
    """(squares, base stats) of an empty room."""
    if name == "attic":
        return game_data(game)[2], [1, 1, 0, 0, 1]
    if name == "floor":
        return plain_room(16, 7), [0, 0, 0, 0, 0]
    raise ValueError(f"unknown room {name}")


def problem_text(game, pieces, room_name, goal, threads, seconds):
    """AF1 text for an empty room and the player's (name, rare) pieces, none of them placed."""
    grid, base = room(game, room_name)
    selected, lower, targets, minimum = GOALS[goal]

    def line(*words):
        return " ".join(str(word) for word in words)

    lines = ["AF1", line("limits", threads, seconds), line("grid", len(grid[0]), len(grid)),
             *(line(*row) for row in grid), line("base", *base),
             line("goal", selected, lower, targets, 0), line("min", *minimum), "max 0 0 0 0 0",
             line("pieces", len(pieces))]
    for name, rare in pieces:
        item = piece(game, name, rare)
        # Not used yet, so its position and direction are all zero.
        lines.append(line(int(item.utility), *item.stats, 0, 0, 0, 0, len(item.cells),
                          *(number for cell in item.cells for number in cell)))
    return "\n".join([*lines, "end", ""])
