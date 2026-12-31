#include "placements.h"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>

namespace {

using CellKey = std::tuple<int, int, int>;

CellKey key(const AFCell& cell) { return {cell.y, cell.x, cell.value}; }

bool before(const AFCell& a, const AFCell& b) { return key(a) < key(b); }

std::vector<CellKey> keys(const std::vector<AFCell>& cells) {
    std::vector<CellKey> result;
    for (const AFCell& cell : cells) result.push_back(key(cell));
    return result;
}

// Could this room square ever take this piece cell, whatever furniture is around it?
bool possible(unsigned char room, unsigned char cell) {
    if (room >= 6) return false;          // outside the room, or kept for cats
    if (cell == 4) return true;           // clearance only has to stay inside
    const bool taken = room == 1 || room == 2 || room == 5;
    // A square that needs a surface may get one from furniture, but never on a solid square.
    if (cell == 3) return room != 1 && room != 5;
    return !taken;
}

bool stands(const AFProblem& problem, const AFShape& shape, int x, int y, int sx) {
    for (int i = 0; i < shape.count; i++) {
        const AFCell& cell = shape.cells[i];
        const int cx = x + cell.x * sx, cy = y + cell.y;
        if (cx < 0 || cx >= problem.width || cy < 0 || cy >= problem.height) return false;
        if (!possible(problem.grid[cy * problem.width + cx], cell.value)) return false;
    }
    return true;
}

// Returns false if keep_going ended the listing partway.
bool add_placements(const AFProblem& problem, int kind, const std::function<bool()>& keep_going,
                    Placements& result) {
    const AFShape& shape = problem.shape[result.kinds[kind].pieces[0]];
    std::set<std::vector<CellKey>> seen;
    result.kinds[kind].first = static_cast<int>(result.all.size());
    // Shape offsets are 0 to 23, so these bounds cover both directions.
    bool going = true;
    for (int sx : {1, -1})
        for (int y = -23; y < problem.height && going; y++) {
            going = keep_going();
            for (int x = -23; going && x < problem.width + 23; x++) {
                if (!stands(problem, shape, x, y, sx)) continue;
                std::vector<AFCell> cells = room_cells(shape, x, y, sx);
                if (seen.insert(keys(cells)).second)
                    result.all.push_back({kind, x, y, sx, std::move(cells)});
            }
        }
    result.kinds[kind].count = static_cast<int>(result.all.size()) - result.kinds[kind].first;
    return going;
}

}  // namespace

std::vector<AFCell> room_cells(const AFShape& shape, int x, int y, int sx) {
    std::vector<AFCell> cells(shape.cells, shape.cells + shape.count);
    for (AFCell& cell : cells) {
        cell.x = static_cast<unsigned char>(x + cell.x * sx);
        cell.y = static_cast<unsigned char>(y + cell.y);
    }
    std::sort(cells.begin(), cells.end(), before);
    return cells;
}

Placements list_placements(const AFProblem& problem, const std::function<bool()>& keep_going) {
    Placements result;
    std::map<std::tuple<std::vector<CellKey>, std::vector<double>, int>, int> known;
    bool going = true;
    for (int i = 0; i < problem.count && going; i++) {
        // Grouping thousands of large shapes takes a while too.
        if (i % 64 == 0) going = keep_going();
        const AFShape& shape = problem.shape[i];
        std::vector<CellKey> cells = keys({shape.cells, shape.cells + shape.count});
        std::sort(cells.begin(), cells.end());
        const auto [entry, added] = known.try_emplace(
            {std::move(cells), {shape.stats, shape.stats + AF_STATS}, shape.utility},
            static_cast<int>(result.kinds.size()));
        if (added) result.kinds.push_back({});
        result.kinds[entry->second].pieces.push_back(i);
    }
    for (int kind = 0; kind < static_cast<int>(result.kinds.size()) && going; kind++)
        going = add_placements(problem, kind, keep_going, result);
    return result;
}
