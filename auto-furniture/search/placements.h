// Every way a piece could stand in the room. The search chooses from this list.
#pragma once
#include <atomic>
#include <vector>
#include "problem.h"

// Interchangeable pieces: the same cells, stats and utility flag.
struct Kind {
    std::vector<int> pieces;  // indexes into rules.shape, ascending
    int first, count;         // this kind's run in Placements::all
};

// One position and direction of a kind that the room itself does not rule out.
// Other furniture may still be in the way, or be needed to hold it up.
struct Placement {
    int kind, x, y, sx;
    std::vector<AFCell> cells;  // room squares covered, sorted by y then x
};

struct Placements {
    std::vector<Kind> kinds;
    // Grouped by kind. Where mirroring covers the same squares, only one direction is listed.
    std::vector<Placement> all;
};

// The room squares a piece covers when placed, in the order Placement keeps them.
std::vector<AFCell> room_cells(const AFShape& shape, int x, int y, int sx);

// stop is checked between kinds. Kinds not reached by then are listed with no positions.
Placements list_placements(const AFProblem& problem, const std::atomic<bool>& stop);
