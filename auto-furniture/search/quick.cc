// Remove-and-refill search with annealing: empty a small box, refill it in a random order of
// preference, and keep the result if it is better, or sometimes when it is a little worse.
#include "quick.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <random>
#include <set>
#include <thread>
#include <utility>
#include "placements.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#define NO_STRICT  // it would otherwise define STRICT, a name used below
#include <windows.h>
#endif

namespace {

using Clock = std::chrono::steady_clock;

// Points of total one point of shortfall, or of a broken limit, costs while searching.
// Only the walk trades them off; the result kept is chosen by allowed() and Score::better.
constexpr double PENALTY = 20;

// How often a round's refill refuses to push a lowered stat above its aim (see refill).
constexpr double STRICT = 0.9;

// The longest the pass adding utility pieces may take. It runs even after a stop, so that a
// stopped search still offers them.
constexpr std::chrono::milliseconds UTILITY_TIME{250};

// The best layout of all threads.
class Best {
  public:
    explicit Best(const std::function<void(const Layout&, Score)>& found) : found_(found) {}

    void offer(const Layout& layout, Score score) {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (layout_ && !score.better(score_)) return;
        // Copied first: running out of memory while assigning over the old one would empty it.
        Layout copy = layout;
        layout_ = std::move(copy);
        score_ = score;
        found_(*layout_, score_);
    }

    // Only call once the searching threads have ended.
    std::optional<Layout> take() { return std::move(layout_); }

  private:
    const std::function<void(const Layout&, Score)>& found_;
    std::mutex mutex_;
    std::optional<Layout> layout_;
    Score score_{};
};

void sum_stats(const AFProblem& rules, const Layout& layout, double stats[AF_STATS]) {
    std::copy(rules.base, rules.base + AF_STATS, stats);
    for (const Placed& placed : layout)
        for (int j = 0; j < AF_STATS; j++) stats[j] += rules.shape[placed.index].stats[j];
}

// The player's layout in an order it can be placed in, found the way af_rebuild does.
// Pieces that no order can place are left out.
Layout current_in_order(const Problem& problem) {
    const AFProblem& rules = problem.rules;
    std::vector<unsigned char> grid(rules.grid, rules.grid + rules.width * rules.height);
    std::vector<bool> done(rules.count);
    Layout layout;
    for (bool progress = true; progress;) {
        progress = false;
        for (int i = 0; i < rules.count; i++) {
            const AFPlacement& spot = problem.current.placement[i];
            if (!spot.used || done[i] || !af_fits(&rules, grid.data(), &rules.shape[i], spot)) continue;
            af_stamp(&rules, grid.data(), &rules.shape[i], spot);
            done[i] = progress = true;
            layout.push_back({i, spot.x, spot.y, spot.sx});
        }
    }
    return layout;
}

// The room while one layout is being built. Pieces are named by placement number.
class Board {
  public:
    Board(const AFProblem& rules, const Placements& list)
        : rules_(rules), list_(list), used_(list.kinds.size()) {
        clear();
    }

    void clear() {
        grid_.assign(rules_.grid, rules_.grid + rules_.width * rules_.height);
        std::fill(used_.begin(), used_.end(), 0);
        std::copy(rules_.base, rules_.base + AF_STATS, stats);
        chosen.clear();
    }

    bool full(int kind) const { return used_[kind] >= static_cast<int>(list_.kinds[kind].pieces.size()); }

    // Whether one more of this kind would take a stat further past its hard limit, or
    // take one of the strict lowered stats further above what the goal asks for.
    bool unwanted(int kind, unsigned strict) const {
        const AFShape& shape = rules_.shape[list_.kinds[kind].pieces[0]];
        for (int j = 0; j < AF_STATS; j++) {
            const unsigned bit = 1u << j;
            if (!(rules_.selected & bit)) continue;
            const double after = stats[j] + shape.stats[j];
            if (af_over_limit(&rules_, j, after) > af_over_limit(&rules_, j, stats[j])) return true;
            const double aim = (rules_.caps & bit) ? rules_.maximum[j] : 0;
            if ((strict & bit) && shape.stats[j] > 0 && after > aim) return true;
        }
        return false;
    }

    // Adds the placement if a piece of its kind is left and it fits now.
    void try_put(int number) {
        const Placement& placement = list_.all[number];
        if (full(placement.kind)) return;
        // The list already rules out what the room forbids, so only furniture is left to check.
        for (const AFCell& cell : placement.cells) {
            const unsigned char there = grid_[cell.y * rules_.width + cell.x];
            if (cell.value == 3 ? there != 2 : cell.value != 4 && there != 0) return;
        }
        for (const AFCell& cell : placement.cells)
            if (cell.value != 3 && cell.value != 4) grid_[cell.y * rules_.width + cell.x] = cell.value;
        used_[placement.kind]++;
        const AFShape& shape = rules_.shape[list_.kinds[placement.kind].pieces[0]];
        for (int j = 0; j < AF_STATS; j++) stats[j] += shape.stats[j];
        chosen.push_back(number);
    }

    std::vector<int> chosen;  // in placing order
    double stats[AF_STATS];   // the room's, with the chosen pieces

  private:
    const AFProblem& rules_;
    const Placements& list_;
    std::vector<unsigned char> grid_;
    std::vector<int> used_;
};

// Names real pieces: identical ones are handed out in turn.
Layout to_layout(const Placements& list, const std::vector<int>& chosen) {
    std::vector<int> taken(list.kinds.size());
    Layout layout;
    for (int number : chosen) {
        const Placement& placement = list.all[number];
        const int index = list.kinds[placement.kind].pieces[taken[placement.kind]++];
        layout.push_back({index, placement.x, placement.y, placement.sx});
    }
    return layout;
}

// The listed placements that match a layout, so a search can continue from it.
std::vector<int> to_numbers(const AFProblem& rules, const Placements& list, const Layout& layout) {
    std::vector<int> kind_of(rules.count);
    for (size_t kind = 0; kind < list.kinds.size(); kind++)
        for (int piece : list.kinds[kind].pieces) kind_of[piece] = static_cast<int>(kind);
    std::vector<int> numbers;
    for (const Placed& placed : layout) {
        const Kind& kind = list.kinds[kind_of[placed.index]];
        // Compare squares, not positions: the list keeps one of two mirror-image directions.
        const auto cells = room_cells(rules.shape[kind.pieces[0]], placed.x, placed.y, placed.sx);
        for (int number = kind.first; number < kind.first + kind.count; number++)
            if (std::equal(cells.begin(), cells.end(), list.all[number].cells.begin(),
                           [](const AFCell& a, const AFCell& b) {
                               return a.x == b.x && a.y == b.y && a.value == b.value;
                           })) {
                numbers.push_back(number);
                break;
            }
    }
    return numbers;
}

// Whether a utility piece can be added without working against any stat: raised and
// unselected stats must not fall, lowered ones must not rise, and no hard limit is crossed.
bool harmless(const AFProblem& rules, const double stats[AF_STATS], const AFShape& shape) {
    for (int j = 0; j < AF_STATS; j++) {
        if ((af_lowered(&rules, j) ? -shape.stats[j] : shape.stats[j]) < 0) return false;
        if ((rules.selected & (1u << j)) && af_over_limit(&rules, j, stats[j] + shape.stats[j]) > 0) return false;
    }
    return true;
}

// The first position, bottom row first, where the piece fits among what is already there.
// Gives up, finding nothing, once the deadline passes.
std::optional<Placed> free_spot(const AFProblem& rules, const unsigned char* grid, int index,
                                Clock::time_point deadline) {
    const AFShape& shape = rules.shape[index];
    // Shape offsets are 0 to 23, so these bounds cover both directions.
    for (int y = -23; y < rules.height && Clock::now() < deadline; y++)
        for (int x = -23; x < rules.width + 23; x++)
            for (int sx : {1, -1}) {
                if (!af_fits(&rules, grid, &shape, {x, y, sx, 1, 1})) continue;
                // af_fits lets an overlay cover a solid square, which the search never does.
                bool covers = false;
                for (int i = 0; i < shape.count; i++) {
                    const AFCell& cell = shape.cells[i];
                    covers |= cell.value == 5 && grid[(y + cell.y) * rules.width + x + cell.x * sx] == 1;
                }
                if (!covers) return Placed{index, x, y, sx};
            }
    return std::nullopt;
}

// Food boxes and the like often change no stat, so the search has little reason to place
// them. This puts unused ones into free space. It only adds; nothing moves or is removed.
void add_utilities(const AFProblem& rules, Layout& layout) {
    const Clock::time_point deadline = Clock::now() + UTILITY_TIME;
    std::vector<unsigned char> grid(rules.grid, rules.grid + rules.width * rules.height);
    std::vector<bool> used(rules.count);
    double stats[AF_STATS];
    sum_stats(rules, layout, stats);
    auto stamp = [&](const Placed& placed) {
        used[placed.index] = true;
        af_stamp(&rules, grid.data(), &rules.shape[placed.index], {placed.x, placed.y, placed.sx, 1, 1});
    };
    for (const Placed& placed : layout) stamp(placed);
    // Another pass after any addition: a piece may need one added later to stand on.
    for (bool progress = true; progress;) {
        progress = false;
        std::set<std::vector<unsigned char>> no_room;  // shapes that did not fit, to try once
        for (int i = 0; i < rules.count; i++) {
            // What has been added so far is a valid layout.
            if (Clock::now() >= deadline) return;
            const AFShape& shape = rules.shape[i];
            if (used[i] || !shape.utility || !harmless(rules, stats, shape)) continue;
            const auto* bytes = reinterpret_cast<const unsigned char*>(shape.cells);
            std::vector<unsigned char> key(bytes, bytes + shape.count * sizeof(AFCell));
            if (no_room.count(key)) continue;
            const std::optional<Placed> spot = free_spot(rules, grid.data(), i, deadline);
            if (!spot) {
                no_room.insert(std::move(key));
                continue;
            }
            stamp(*spot);
            layout.push_back(*spot);
            for (int j = 0; j < AF_STATS; j++) stats[j] += shape.stats[j];
            progress = true;
        }
    }
}

struct Value {
    Score score;
    bool allowed;
    double walk;  // one number for the annealing to compare
};

Value evaluate(const AFProblem& rules, const double stats[AF_STATS]) {
    double broken = 0;
    for (int j = 0; j < AF_STATS; j++)
        if (rules.selected & (1u << j)) broken += af_over_limit(&rules, j, stats[j]);
    const Score result = score(rules, stats);
    return {result, allowed(rules, stats), result.total - PENALTY * (result.shortfall + broken)};
}

// The share of the search time used since begin; 1 or more once it is up.
double used_since(Clock::time_point begin, double seconds) {
    return std::chrono::duration<double>(Clock::now() - begin).count() / seconds;
}

// Threads run at slightly different paces; the progress shown must never go back.
void raise(std::atomic<int>& progress, int value) {
    int seen = progress;
    while (seen < value && !progress.compare_exchange_weak(seen, value)) {}
}

class Search {
  public:
    Search(const AFProblem& rules, const Placements& list, int seed)
        : rules_(rules), list_(list), board_(rules, list), random_(seed) {}

    void run(std::vector<int> current, Clock::time_point begin, const Problem& problem,
             const std::atomic<bool>& stop, std::atomic<int>& progress, Best& best) {
        board_.clear();
        for (int number : current) board_.try_put(number);
        double current_walk = evaluate(rules_, board_.stats).walk;
        std::optional<Score> mine;  // saves taking the lock for what cannot be a new best
        for (int round = 0; !stop; round++) {
            const double elapsed = used_since(begin, problem.seconds);
            if (!(elapsed < 1) || (problem.max_rounds && round >= problem.max_rounds)) break;
            raise(progress, static_cast<int>(1000 * elapsed));
            // With a round limit, annealing follows the rounds so that results do not
            // depend on how fast the machine is.
            const double done = problem.max_rounds ? static_cast<double>(round) / problem.max_rounds : elapsed;
            rebuild_outside_box(current);
            refill(stop);
            const Value value = evaluate(rules_, board_.stats);
            // Worse results are accepted less and less often as time runs out.
            const double temperature = 2.0 * (1 - done) + 0.05;
            if (value.walk >= current_walk || unit() < std::exp((value.walk - current_walk) / temperature)) {
                current_walk = value.walk;
                current = board_.chosen;
            }
            if (value.allowed && (!mine || value.score.better(*mine))) {
                mine = value.score;
                best.offer(to_layout(list_, board_.chosen), value.score);
            }
        }
        if (!stop) raise(progress, 1000);
    }

  private:
    double unit() { return random_() / 4294967296.0; }  // 0 up to but not including 1

    int below(int limit) { return static_cast<int>(random_() % static_cast<unsigned>(limit)); }

    // Puts the pieces back, leaving out those that reach into a random box. A piece that
    // loses what held it up no longer fits and drops out too.
    void rebuild_outside_box(const std::vector<int>& current) {
        const int x = below(rules_.width), y = below(rules_.height);
        const int reach_x = 1 + below(5), reach_y = 1 + below(4);
        board_.clear();
        for (int number : current) {
            bool hit = false;
            for (const AFCell& cell : list_.all[number].cells)
                hit |= cell.value != 4 && std::abs(cell.x - x) <= reach_x && std::abs(cell.y - y) <= reach_y;
            if (!hit) board_.try_put(number);
        }
    }

    // How much each stat is wanted this round. Varying it explores different trade-offs.
    void draw_weights(double weights[AF_STATS]) {
        for (int j = 0; j < AF_STATS; j++) {
            const unsigned bit = 1u << j;
            const bool floor_or_cap = af_has_limit(&rules_, j) != 0;
            if (!(rules_.selected & bit))
                weights[j] = 0;
            else if (af_lowered(&rules_, j))
                // With a hard floor, raising the stat is sometimes what is needed.
                weights[j] = floor_or_cap ? 1.5 - 3 * unit() : -1.5 * unit();
            else if (floor_or_cap)
                weights[j] = 1 - 1.5 * unit();
            else
                weights[j] = 1 + ((rules_.targets & bit) ? 1.5 * unit() : 0);
        }
    }

    // A stop leaves the refill unfinished; what is placed so far is still a valid layout.
    void refill(const std::atomic<bool>& stop) {
        double weights[AF_STATS];
        draw_weights(weights);
        const double noise = 0.2 + 1.5 * unit();
        // Weights alone always take a piece whose other stats outweigh a small penalty, even
        // where the goal can only be met without it. Some rounds refuse such pieces outright;
        // the others allow them, so that a later piece can make up for them.
        unsigned strict = 0;
        for (int j = 0; j < AF_STATS; j++)
            if (af_lowered(&rules_, j) && unit() < STRICT) strict |= 1u << j;
        order_.clear();
        for (size_t kind = 0; kind < list_.kinds.size() && !stop; kind++) {
            if (!list_.kinds[kind].count || board_.full(static_cast<int>(kind))) continue;
            const AFShape& shape = rules_.shape[list_.kinds[kind].pieces[0]];
            double value = 0;
            for (int j = 0; j < AF_STATS; j++) value += weights[j] * shape.stats[j];
            // Value for the room it takes. The noise also lets some useless pieces in,
            // which can matter as something to stand or hang things on.
            value = value / std::sqrt(std::max(shape.solid, 1)) + (unit() - 0.5) * noise;
            if (value > 0) order_.push_back({value, static_cast<int>(kind)});
        }
        std::sort(order_.begin(), order_.end(), std::greater<>());
        // The second pass places what needed furniture that came later in the first.
        for (int pass = 0; pass < 2; pass++)
            for (const auto& [value, number] : order_) {
                const Kind& kind = list_.kinds[number];
                const int start = below(kind.count);
                for (int i = 0; !stop && i < kind.count && !board_.full(number) && !board_.unwanted(number, strict); i++)
                    board_.try_put(kind.first + (start + i) % kind.count);
            }
    }

    const AFProblem& rules_;
    const Placements& list_;
    Board board_;
    std::mt19937 random_;
    std::vector<std::pair<double, int>> order_;  // value and kind, kept to reuse its memory
};

// Offers the current layout, then everything the search threads find. May throw; an
// exception on a search thread ends that thread and sets failed.
void search(const Problem& problem, const std::atomic<bool>& stop, std::atomic<int>& progress,
            Clock::time_point begin, Best& best, std::atomic<bool>& failed) {
    const AFProblem& rules = problem.rules;
    // What the player has now comes first, so the result is never worse. The empty room
    // is offered too, as it may be the only layout within the limits.
    const Layout current = current_in_order(problem);
    for (const Layout& layout : {current, Layout{}}) {
        double stats[AF_STATS];
        sum_stats(rules, layout, stats);
        if (allowed(rules, stats)) best.offer(layout, score(rules, stats));
    }
    // Listing a large room takes a while, so progress moves here too. It stops short of
    // 1000, which would say the search is over. No round runs once the time is up, so the
    // listing ends then too.
    const Placements list = list_placements(rules, [&] {
        const double used = used_since(begin, problem.seconds);
        raise(progress, static_cast<int>(std::min(999.0, 1000 * used)));
        return !stop && used < 1;
    });
    if (list.all.empty() || stop || !(used_since(begin, problem.seconds) < 1)) return;
    const std::vector<int> start = to_numbers(rules, list, current);
#ifdef _WIN32
    // Windows gives a new thread normal priority, not its creator's. The mod searches below
    // normal, so the threads it starts here must follow.
    const int priority = GetThreadPriority(GetCurrentThread());
#endif
    std::vector<std::thread> threads;
    threads.reserve(problem.threads);
    // Nothing may leave a thread, nor skip the joins. Running out of memory ends that
    // thread's search and keeps the best layout found so far.
    try {
        for (int i = 0; i < problem.threads; i++)
            threads.emplace_back([&, i] {
#ifdef _WIN32
                SetThreadPriority(GetCurrentThread(), priority);
#endif
                try {
                    Search(rules, list, i + 1).run(start, begin, problem, stop, progress, best);
                } catch (...) {
                    failed = true;
                }
            });
    } catch (...) {  // a thread could not be started; the others carry on
        failed = true;
    }
    for (std::thread& thread : threads) thread.join();
}

}  // namespace

SearchResult quick_search(const Problem& problem, const std::atomic<bool>& stop,
                          const std::function<void(const Layout&, Score)>& found,
                          std::atomic<int>& progress) {
    const Clock::time_point begin = Clock::now();
    const AFProblem& rules = problem.rules;
    std::atomic<bool> failed{false};
    Best best(found);
    try {
        search(problem, stop, progress, begin, best, failed);
    } catch (...) {
        failed = true;
    }
    // Over, however it ended: finished, nothing to place, or nothing able to run.
    if (!stop) raise(progress, 1000);
    std::optional<Layout> result = best.take();
    if (result) {
        try {
            double stats[AF_STATS];
            sum_stats(rules, *result, stats);
            const Score before = score(rules, stats);
            // Filled on a copy, so a failure leaves the layout found by the search.
            Layout filled = *result;
            add_utilities(rules, filled);
            result = std::move(filled);
            sum_stats(rules, *result, stats);
            // The pieces added can improve the score, which counts as one more find.
            if (score(rules, stats).better(before)) found(*result, score(rules, stats));
        } catch (...) {
            failed = true;
        }
    }
    return {std::move(result), failed};
}
