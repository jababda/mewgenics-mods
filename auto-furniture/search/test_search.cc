// Search tests. AFProblem is several MB, so problems live on the heap.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <memory>
#include <new>
#include <random>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <thread>
#include "goal.h"
#include "placements.h"
#include "problem.h"
#include "quick.h"

#define CHECK(condition) \
    do { if (!(condition)) { std::printf("FAIL line %d: %s\n", __LINE__, #condition); std::exit(1); } } while (0)

// Lets a test make memory run out on every thread but its own.
static std::atomic<bool> fail_other_threads{false};
static thread_local bool main_thread = false;

void* operator new(std::size_t size) {
    if (fail_other_threads && !main_thread) throw std::bad_alloc();
    if (void* memory = std::malloc(size ? size : 1)) return memory;
    throw std::bad_alloc();
}
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }

namespace {

enum { COMFORT, STIMULATION, HEALTH, EVOLUTION, APPEAL };
constexpr unsigned bit(int stat) { return 1u << stat; }

std::unique_ptr<AFProblem> goal(unsigned selected, unsigned lower) {
    auto p = std::make_unique<AFProblem>();
    p->selected = selected;
    p->lower = lower;
    return p;
}

void goal_lowered_defaults_to_zero() {
    auto p = goal(bit(COMFORT), bit(COMFORT));
    double above[AF_STATS] = {3}, zero[AF_STATS] = {0}, below[AF_STATS] = {-4};
    CHECK(score(*p, above).shortfall == 3);
    CHECK(score(*p, zero).shortfall == 0);
    CHECK(score(*p, below).shortfall == 0);
}

void goal_lowered_max() {
    auto p = goal(bit(COMFORT), bit(COMFORT));
    p->caps = bit(COMFORT);
    p->maximum[COMFORT] = -5;
    double stats[AF_STATS] = {-3};
    CHECK(score(*p, stats).shortfall == 2);
    CHECK(allowed(*p, stats));
}

void goal_raised_min_is_target() {
    auto p = goal(bit(APPEAL), 0);
    p->targets = bit(APPEAL);
    p->minimum[APPEAL] = 10;
    double stats[AF_STATS] = {0, 0, 0, 0, 7};
    CHECK(score(*p, stats).shortfall == 3);
    CHECK(score(*p, stats).total == 7);
    CHECK(allowed(*p, stats));
    // A fractional Min is still unmet by the whole stat below it.
    p->minimum[APPEAL] = 7.5;
    CHECK(score(*p, stats).shortfall == 1);
}

void goal_total() {
    // Comfort is lowered and Stimulation unselected: neither joins a raised total.
    auto p = goal(bit(APPEAL) | bit(HEALTH) | bit(COMFORT), bit(COMFORT));
    double raised[AF_STATS] = {-9, 50, 3, 0, 20};
    CHECK(score(*p, raised).total == 23);
    auto q = goal(bit(COMFORT) | bit(HEALTH), bit(COMFORT) | bit(HEALTH));
    double lowered[AF_STATS] = {-4, 50, -2, 0, 20};
    CHECK(score(*q, lowered).total == 6);
    CHECK(score(*q, lowered).shortfall == 0);
    CHECK((Score{0, 1}.better(Score{1, 99})));
    CHECK((Score{2, 5}.better(Score{2, 4})));
    CHECK((!Score{2, 4}.better(Score{2, 4})));
    CHECK((!Score{1, 99}.better(Score{0, 1})));
}

void goal_limits() {
    auto p = goal(bit(APPEAL) | bit(COMFORT), bit(COMFORT));
    p->caps = bit(APPEAL);
    p->maximum[APPEAL] = 5;
    p->targets = bit(COMFORT);
    p->minimum[COMFORT] = -4;
    double at[AF_STATS] = {-4, 0, 0, 0, 5}, over[AF_STATS] = {-4, 0, 0, 0, 6}, under[AF_STATS] = {-5, 0, 0, 0, 5};
    CHECK(allowed(*p, at));
    CHECK(!allowed(*p, over));
    CHECK(!allowed(*p, under));
    // Bounds left on a stat that is no longer selected never count.
    p->selected = bit(COMFORT);
    CHECK(allowed(*p, over));
}

// A limit or target missed by less than any tolerance is still missed.
void goal_exact_edges() {
    auto p = goal(bit(APPEAL) | bit(COMFORT), bit(COMFORT));
    double stats[AF_STATS] = {0, 0, 0, 0, 5};
    p->caps = bit(APPEAL);
    p->maximum[APPEAL] = 4.999999995;
    CHECK(!allowed(*p, stats));
    p->caps = 0;
    p->targets = bit(COMFORT);
    p->minimum[COMFORT] = 0.000000005;
    CHECK(!allowed(*p, stats));
    p->targets = bit(APPEAL);
    p->minimum[APPEAL] = 6.000000005;
    CHECK(score(*p, stats).shortfall == 2);
}

// A 3x2 room with a floor surface, one placed table and one unused cup.
const char* const TWO_PIECES =
    "AF1\n"
    "limits 4 5\n"
    "grid 3 2\n"
    "2 2 2\n"
    "0 0 6\n"
    "base 1 2 3 4 5\n"
    "goal 17 1 16 1\n"
    "min 0 0 0 0 7.5\n"
    "max -2 0 0 0 0\n"
    "pieces 2\n"
    "1 -1 0 0 0 4 1 1 0 -1 2 0 0 2 1 0 2\n"
    "0 0 0 0 0 3 0 0 0 1 2 0 0 3 0 1 1\n"
    "end\n";

std::string with(const std::string& from, const std::string& to) {
    std::string text = TWO_PIECES;
    size_t at = text.find(from);
    CHECK(at != std::string::npos);
    return text.replace(at, from.size(), to);
}

bool rejected(const std::string& text) {
    auto problem = std::make_unique<Problem>();
    std::istringstream in(text);
    std::string error;
    return !read_problem(in, *problem, error) && !error.empty();
}

void read_round_trip() {
    auto problem = std::make_unique<Problem>();
    std::istringstream in(std::string(TWO_PIECES) + "stop\n");
    std::string error;
    CHECK(read_problem(in, *problem, error));
    const AFProblem& r = problem->rules;
    CHECK(problem->threads == 4 && problem->seconds == 5 && problem->max_rounds == 0);
    CHECK(r.width == 3 && r.height == 2 && r.count == 2);
    CHECK(r.grid[0] == 2 && r.grid[2] == 2 && r.grid[3] == 0 && r.grid[5] == 6);
    CHECK(r.base[0] == 1 && r.base[4] == 5);
    CHECK(r.selected == 17 && r.lower == 1 && r.targets == 16 && r.caps == 1);
    CHECK(r.minimum[4] == 7.5 && r.maximum[0] == -2);
    CHECK(r.shape[0].utility == 1 && r.shape[0].stats[0] == -1 && r.shape[0].stats[4] == 4);
    CHECK(r.shape[0].count == 2 && r.shape[0].solid == 2);
    CHECK(r.shape[0].cells[1].x == 1 && r.shape[0].cells[1].y == 0 && r.shape[0].cells[1].value == 2);
    CHECK(r.shape[1].utility == 0 && r.shape[1].count == 2 && r.shape[1].solid == 1);
    CHECK(r.shape[1].cells[0].value == 3 && r.shape[1].cells[1].y == 1);
    const AFPlacement& table = problem->current.placement[0];
    CHECK(table.used == 1 && table.x == 1 && table.y == 0 && table.sx == -1 && table.sy == 1);
    CHECK(problem->current.placement[1].used == 0);
    // Current stats are the base plus the placed pieces only.
    CHECK(problem->current.used == 1);
    CHECK(problem->current.stats[0] == 0 && problem->current.stats[4] == 9);
    // The reader stops at "end" so a later "stop" can still be read.
    std::string next;
    CHECK(std::getline(in, next) && next == "stop");

    CHECK(rejected(with("end\n", "")));
    CHECK(rejected(with("AF1", "AF2")));
    CHECK(rejected(with("grid 3 2", "grid 65 2")));
    CHECK(rejected(with("0 1 1\nend", "0 1 6\nend")));
    CHECK(rejected(with("1 -1 0 0 0 4", "1 -1.5 0 0 0 4")));
    // Values that would wrap into range when stored in a byte, and short or long lines.
    CHECK(rejected(with("2 2 2\n", "258 2 2\n")));
    CHECK(rejected(with("0 1 1\nend", "0 1 257\nend")));
    CHECK(rejected(with("2 2 2\n", "2 2\n")));
    CHECK(rejected(with("base 1 2 3 4 5", "base 1 2 3 4 5 6")));
    CHECK(rejected(with("base 1 2 3 4 5", "base 1 2 3 4 nan")));
    CHECK(rejected(with("goal 17 1 16 1", "goal 17 2 16 1")));
    CHECK(rejected(with("pieces 2", "pieces 3")));
    CHECK(rejected(with("pieces 2", "pieces 2049")));
    CHECK(rejected(with("limits 4 5", "limits 0 5")));
    CHECK(rejected(with("limits 4 5", "limits 4 120 5")));
    CHECK(rejected(""));
}

// Stands in for running out of memory partway through a line.
struct FailingInput : std::streambuf {
    int_type underflow() override { throw std::length_error("string too long"); }
};

void read_reports_any_failure() {
    auto problem = std::make_unique<Problem>();
    FailingInput buffer;
    std::istream in(&buffer);
    // Without this the stream would swallow the exception itself.
    in.exceptions(std::ios::badbit);
    std::string error;
    bool read = true;
    try {
        read = read_problem(in, *problem, error);
    } catch (const std::exception&) {
        CHECK(!"read_problem let an exception out");
    }
    CHECK(!read && !error.empty());
}

// A problem with an empty room and the given goal. The search ends after a fixed number of
// rounds, with time to spare, so results do not depend on how fast the machine is.
std::unique_ptr<Problem> room(int width, int height, unsigned selected, unsigned lower) {
    auto problem = std::make_unique<Problem>();
    problem->rules.width = width;
    problem->rules.height = height;
    problem->rules.selected = selected;
    problem->rules.lower = lower;
    problem->threads = 2;
    problem->seconds = 60;
    problem->max_rounds = 2000;
    return problem;
}

void add_piece(Problem& problem, std::initializer_list<AFCell> cells, int stat, double value) {
    AFShape& shape = problem.rules.shape[problem.rules.count++];
    for (const AFCell& cell : cells) {
        shape.cells[shape.count++] = cell;
        if (cell.value <= 2 || cell.value == 5) shape.solid++;
    }
    shape.stats[stat] = value;
}

void place(Problem& problem, int piece, int x, int y) {
    problem.current.placement[piece] = {x, y, 1, 1, 1};
}

void layout_stats(const AFProblem& rules, const Layout& layout, double stats[AF_STATS]) {
    for (int j = 0; j < AF_STATS; j++) stats[j] = rules.base[j];
    for (const Placed& placed : layout)
        for (int j = 0; j < AF_STATS; j++) stats[j] += rules.shape[placed.index].stats[j];
}

// Places the layout one piece at a time, as the game would.
bool places_in_order(const AFProblem& rules, const Layout& layout) {
    unsigned char grid[AF_CELLS];
    std::copy(rules.grid, rules.grid + AF_CELLS, grid);
    std::vector<bool> used(rules.count);
    for (const Placed& placed : layout) {
        if (placed.index < 0 || placed.index >= rules.count || used[placed.index]) return false;
        used[placed.index] = true;
        const AFPlacement spot = {placed.x, placed.y, placed.sx, 1, 1};
        if (!af_fits(&rules, grid, &rules.shape[placed.index], spot)) return false;
        af_stamp(&rules, grid, &rules.shape[placed.index], spot);
    }
    return true;
}

Score layout_score(const AFProblem& rules, const Layout& layout) {
    double stats[AF_STATS];
    layout_stats(rules, layout, stats);
    return score(rules, stats);
}

bool layout_allowed(const AFProblem& rules, const Layout& layout) {
    double stats[AF_STATS];
    layout_stats(rules, layout, stats);
    return allowed(rules, stats);
}

// Runs the quick start and checks every report: placeable, allowed and strictly better.
std::optional<Layout> checked_quick(const Problem& problem) {
    std::atomic<bool> stop{false};
    std::atomic<int> progress{0};
    std::optional<Score> last;
    Layout reported;
    std::atomic<int> inside{0};
    auto [best, failed] = quick_search(problem, stop, [&](const Layout& layout, Score value) {
        CHECK(inside.fetch_add(1) == 0);
        CHECK(places_in_order(problem.rules, layout));
        CHECK(layout_allowed(problem.rules, layout));
        const Score real = layout_score(problem.rules, layout);
        CHECK(real.shortfall == value.shortfall && real.total == value.total);
        CHECK(!last || value.better(*last));
        last = value;
        reported = layout;
        inside.fetch_sub(1);
    }, progress);
    CHECK(!failed);
    CHECK(best.has_value() == last.has_value());
    if (best) {
        CHECK(places_in_order(problem.rules, *best));
        CHECK(!last->better(layout_score(problem.rules, *best)));
        CHECK(!layout_score(problem.rules, *best).better(*last));
    }
    return best;
}

void placements_group_identical_pieces() {
    auto problem = room(3, 1, bit(APPEAL), 0);
    // Two equal blocks with their cells listed in a different order, and one that differs in stats.
    add_piece(*problem, {{0, 0, 1}, {1, 0, 1}}, APPEAL, 1);
    add_piece(*problem, {{1, 0, 1}, {0, 0, 1}}, APPEAL, 1);
    add_piece(*problem, {{0, 0, 1}, {1, 0, 1}}, APPEAL, 2);
    const Placements list = list_placements(problem->rules, [] { return true; });
    CHECK(list.kinds.size() == 2);
    CHECK((list.kinds[0].pieces == std::vector<int>{0, 1}));
    // Mirroring a symmetric block covers the same squares, so each kind has two positions.
    CHECK(list.kinds[0].count == 2 && list.kinds[1].count == 2 && list.all.size() == 4);
    CHECK(list.kinds[1].first == 2 && list.all[2].kind == 1);
    CHECK(list.all[0].cells[0].x == 0 && list.all[0].cells[1].x == 1);
}

void quick_never_worse() {
    // The big block already in place beats the small one that could replace it.
    auto problem = room(2, 1, bit(APPEAL), 0);
    add_piece(*problem, {{0, 0, 1}}, APPEAL, 1);
    add_piece(*problem, {{0, 0, 1}, {1, 0, 1}}, APPEAL, 9);
    place(*problem, 1, 0, 0);
    const auto best = checked_quick(*problem);
    CHECK(best && layout_score(problem->rules, *best).total == 9);
    CHECK(best->size() == 1 && (*best)[0].index == 1);
}

void quick_valid() {
    std::mt19937 random(7);
    auto pick = [&](int n) { return static_cast<int>(random() % n); };
    int placed = 0;
    for (int round = 0; round < 20; round++) {
        const unsigned selected = 1 + pick(31);
        auto problem = room(3 + pick(5), 2 + pick(4), selected, selected & pick(32));
        problem->threads = 4;
        problem->max_rounds = 200;
        AFProblem& rules = problem->rules;
        for (int i = 0; i < rules.width * rules.height; i++)
            rules.grid[i] = static_cast<unsigned char>(i < rules.width && pick(2) ? 2 : pick(8) ? 0 : 6);
        rules.targets = selected & pick(32);
        rules.caps = selected & pick(32) & ~rules.targets;
        for (int j = 0; j < AF_STATS; j++) {
            rules.minimum[j] = pick(5) - 4;
            rules.maximum[j] = pick(5);
        }
        const int pieces = 1 + pick(10);
        for (int i = 0; i < pieces; i++) {
            // A base that needs a surface, and a body that may offer one above it.
            const unsigned char foot = static_cast<unsigned char>(pick(2) ? 3 : 1);
            const unsigned char top = static_cast<unsigned char>(pick(2) ? 2 : pick(2) ? 1 : 4);
            add_piece(*problem, {{0, 0, foot}, {0, 1, top}, {1, 1, 1}}, pick(AF_STATS), pick(7) - 3);
            rules.shape[i].stats[pick(AF_STATS)] += pick(5) - 2;
        }
        const auto best = checked_quick(*problem);
        if (best) placed += static_cast<int>(best->size());
    }
    CHECK(placed > 0);
}

// A piece that hangs from another must be listed after it.
void quick_stacks_furniture() {
    auto problem = room(1, 3, bit(APPEAL), 0);
    add_piece(*problem, {{0, 0, 3}, {0, 1, 1}}, APPEAL, 5);
    add_piece(*problem, {{0, 0, 2}}, APPEAL, 1);
    const auto best = checked_quick(*problem);
    CHECK(best && best->size() == 2 && (*best)[0].index == 1);
}

void quick_reaches_targets() {
    // Comfort is lowered to 0 and Appeal must reach 4: only the two quiet pieces do both.
    auto problem = room(2, 1, bit(COMFORT) | bit(APPEAL), bit(COMFORT));
    problem->rules.targets = bit(APPEAL);
    problem->rules.minimum[APPEAL] = 4;
    add_piece(*problem, {{0, 0, 1}, {1, 0, 1}}, APPEAL, 5);
    problem->rules.shape[0].stats[COMFORT] = 3;
    add_piece(*problem, {{0, 0, 1}}, APPEAL, 2);
    add_piece(*problem, {{0, 0, 1}}, APPEAL, 2);
    const auto best = checked_quick(*problem);
    CHECK(best && layout_score(problem->rules, *best).shortfall == 0);
    CHECK(layout_score(problem->rules, *best).total == 4);
}

// The big piece is worth far more than the penalty the weights give its Evolution, yet the
// goal can only be met without it.
void quick_leaves_out_harmful() {
    auto problem = room(1, 1, bit(EVOLUTION) | bit(APPEAL), bit(EVOLUTION));
    add_piece(*problem, {{0, 0, 1}}, APPEAL, 5);
    problem->rules.shape[0].stats[EVOLUTION] = 1;
    add_piece(*problem, {{0, 0, 1}}, APPEAL, 1);
    const auto best = checked_quick(*problem);
    CHECK(best && layout_score(problem->rules, *best).shortfall == 0);
    CHECK(layout_score(problem->rules, *best).total == 1);
}

// Runs the search on another thread's schedule: sets stop after the delay and returns how
// long the search took to come back from then.
std::chrono::milliseconds stop_latency(const Problem& problem, int delay_ms, std::optional<Layout>& best,
                                       std::atomic<int>& progress) {
    using Clock = std::chrono::steady_clock;
    std::atomic<bool> stop{delay_ms == 0};
    Clock::time_point stopped = Clock::now();
    std::thread stopper([&] {
        if (!delay_ms) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
        stopped = Clock::now();
        stop = true;
    });
    SearchResult result = quick_search(problem, stop, [](const Layout&, Score) {}, progress);
    CHECK(!result.failed);
    best = std::move(result.best);
    const Clock::time_point returned = Clock::now();
    stopper.join();
    const auto latency = std::chrono::duration_cast<std::chrono::milliseconds>(returned - stopped);
    std::printf("  stop after %d ms: returned %d ms later\n", delay_ms, static_cast<int>(latency.count()));
    return latency;
}

void quick_stops() {
    auto problem = room(8, 4, bit(APPEAL), 0);
    for (int i = 0; i < 40; i++) add_piece(*problem, {{0, 0, 1}, {1, 0, 1}}, APPEAL, i);
    problem->max_rounds = 0;
    problem->seconds = 30;
    std::optional<Layout> best;
    std::atomic<int> progress{0};
    CHECK(stop_latency(*problem, 50, best, progress) < std::chrono::milliseconds(250) && best);
}

// The largest room with 600 different kinds: listing every position takes far longer than
// a player would wait after pressing Stop. One piece is already placed.
std::unique_ptr<Problem> huge_room() {
    auto problem = room(64, 64, bit(APPEAL), 0);
    for (int i = 0; i < 600; i++) add_piece(*problem, {{0, 0, 1}}, APPEAL, i + 1);
    place(*problem, 5, 7, 0);
    problem->max_rounds = 0;
    problem->seconds = 30;
    return problem;
}

void stop_during_listing() {
    auto problem = huge_room();
    std::optional<Layout> best;
    std::atomic<int> progress{0};
    CHECK(stop_latency(*problem, 0, best, progress) < std::chrono::milliseconds(50));
    CHECK(best && best->size() == 1 && (*best)[0].index == 5 && (*best)[0].x == 7);
}

// The first delay lands while positions are being listed. The second is long enough for the
// listing to finish on this kind of machine, so that it lands while the room is being refilled.
void stop_during_search() {
    auto problem = huge_room();
    for (int delay : {200, 3000}) {
        std::optional<Layout> best;
        std::atomic<int> progress{0};
        CHECK(stop_latency(*problem, delay, best, progress) < std::chrono::milliseconds(250));
        CHECK(best && !best->empty());
    }
}

// One large shape alone has thousands of positions, each costing as many steps as it has cells.
void add_large_shapes(Problem& problem, int kinds) {
    for (int i = 0; i < kinds; i++) {
        add_piece(problem, {}, APPEAL, i + 1);
        AFShape& shape = problem.rules.shape[problem.rules.count - 1];
        for (int cell = 0; cell < 576; cell++)
            shape.cells[cell] = {static_cast<unsigned char>(cell % 24), static_cast<unsigned char>(cell / 24), 1};
        shape.count = shape.solid = 576;
    }
}

// A single shape can have thousands of positions, so it is not enough to ask between shapes.
void listing_stops_within_a_shape() {
    auto problem = room(64, 64, bit(APPEAL), 0);
    add_large_shapes(*problem, 1);
    int asked = 0;
    const Placements list = list_placements(problem->rules, [&] { return ++asked < 40; });
    // The whole shape fits in 41 rows of 41 positions.
    CHECK(!list.all.empty() && list.all.size() < 41 * 41);
    CHECK(list.kinds[0].count == static_cast<int>(list.all.size()));
    CHECK(asked == 40);
}

void stop_during_large_shapes() {
    auto problem = room(64, 64, bit(APPEAL), 0);
    add_large_shapes(*problem, 12);
    problem->max_rounds = 0;
    problem->seconds = 30;
    std::optional<Layout> best;
    std::atomic<int> progress{0};
    // Well inside the 250 ms a player would notice, to leave room for slower machines.
    CHECK(stop_latency(*problem, 20, best, progress) < std::chrono::milliseconds(50));
    CHECK(best && best->empty());
}

// Runs quick_search without a stop and returns how long the whole call took.
std::chrono::milliseconds search_time(const Problem& problem, SearchResult& result, std::atomic<int>& progress) {
    using Clock = std::chrono::steady_clock;
    std::atomic<bool> stop{false};
    const Clock::time_point begin = Clock::now();
    result = quick_search(problem, stop, [](const Layout&, Score) {}, progress);
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - begin);
}

// Listing that outlasts the search time ends with it, as no round would run after it anyway.
void time_up_during_listing() {
    auto problem = room(64, 64, bit(APPEAL), 0);
    add_large_shapes(*problem, 100);
    place(*problem, 0, 0, 0);
    problem->max_rounds = 0;
    problem->seconds = 0.2;
    SearchResult result;
    std::atomic<int> progress{0};
    const auto took = search_time(*problem, result, progress);
    std::printf("  0.2 s search of a slow listing: returned after %d ms\n", static_cast<int>(took.count()));
    // Far above the 0.2 s, so that a busy machine passes; the whole listing takes far longer.
    CHECK(took < std::chrono::milliseconds(1000));
    CHECK(!result.failed && progress == 1000);
    CHECK(result.best && result.best->size() == 1 && (*result.best)[0].index == 0);
}

// Utility shapes that fail only at their last square, all different, make the pass after the
// search as slow as it gets. It has its own time limit, as Stop does not skip it.
void utility_pass_is_limited() {
    auto problem = room(64, 64, bit(APPEAL), 0);
    add_piece(*problem, {{0, 0, 1}}, APPEAL, 0);
    problem->rules.shape[0].utility = 1;
    add_large_shapes(*problem, AF_ITEMS - 1);
    for (int i = 1; i < AF_ITEMS; i++) {
        AFShape& shape = problem->rules.shape[i];
        shape.utility = 1;
        shape.stats[APPEAL] = 0;
        shape.cells[575].value = 3;  // needs a surface, which the room never has
        // The pass tries equal shapes once, so give each its own order of squares.
        std::swap(shape.cells[i % 575], shape.cells[(i % 575 + 1 + i / 575) % 575]);
    }
    std::optional<Layout> best;
    std::atomic<int> progress{0};
    // Far above the limit of 0.25 s, so that a busy machine passes.
    CHECK(stop_latency(*problem, 0, best, progress) < std::chrono::milliseconds(1500));
    // What was added before the time ran out is kept.
    CHECK(best && best->size() == 1 && (*best)[0].index == 0);
}

// The bar has to move while a large room is still being listed.
void progress_during_listing() {
    auto problem = huge_room();
    std::optional<Layout> best;
    std::atomic<int> progress{0};
    stop_latency(*problem, 200, best, progress);
    CHECK(best && best->size() == 1);  // no search thread had started
    CHECK(progress > 0 && progress < 1000);
}

// A room where the search finds something better than the current, empty, layout.
std::unique_ptr<Problem> improvable() {
    auto problem = room(8, 4, bit(APPEAL), 0);
    for (int i = 0; i < 12; i++) add_piece(*problem, {{0, 0, 1}, {1, 0, 1}}, APPEAL, i + 1);
    problem->max_rounds = 0;
    problem->seconds = 0.2;
    return problem;
}

// Whatever found throws, the search ends normally and keeps what it had found.
void found_throwing_is_reported() {
    auto problem = improvable();
    // Throwing on the first report happens before any thread starts, later ones on a thread.
    for (int good_reports : {0, 1}) {
        std::atomic<bool> stop{false};
        std::atomic<int> progress{0};
        int reports = 0;
        const SearchResult result = quick_search(*problem, stop, [&](const Layout&, Score) {
            if (reports++ >= good_reports) throw 7;
        }, progress);
        CHECK(result.failed && result.best);
        CHECK(places_in_order(problem->rules, *result.best));
        CHECK(!good_reports || !result.best->empty());
        CHECK(progress == 1000);
    }
}

// Every search thread runs out of memory as it starts.
void workers_failing_is_reported() {
    auto problem = improvable();
    place(*problem, 0, 0, 0);
    std::atomic<bool> stop{false};
    std::atomic<int> progress{0};
    fail_other_threads = true;
    const SearchResult result = quick_search(*problem, stop, [](const Layout&, Score) {}, progress);
    fail_other_threads = false;
    CHECK(result.failed && result.best && result.best->size() == 1);
    CHECK(progress == 1000);
}

// Food boxes and the like fill free space afterwards, but only where they harm nothing.
void utility_added_last() {
    struct Case { int stat; double value; unsigned lower; bool limit; bool added; };
    // Appeal is raised, Comfort is selected (lowered where given), Health is unselected.
    const Case cases[] = {
        {APPEAL, 0, 0, false, true},
        {APPEAL, 2, 0, false, true},
        {HEALTH, 1, 0, false, true},
        {HEALTH, -1, 0, false, false},
        {APPEAL, -1, 0, false, false},
        {COMFORT, 1, bit(COMFORT), false, false},
        {COMFORT, -1, bit(COMFORT), false, true},
        // A Max of 1 on raised Appeal, and a Min of 0 on lowered Comfort, are hard limits.
        {APPEAL, 2, 0, true, false},
        {COMFORT, -1, bit(COMFORT), true, false},
    };
    for (const Case& c : cases)
        for (bool stopped : {false, true}) {
            auto problem = room(2, 1, bit(APPEAL) | bit(COMFORT), c.lower);
            if (c.limit && c.stat == APPEAL) {
                problem->rules.caps = bit(APPEAL);
                problem->rules.maximum[APPEAL] = 1;
            }
            if (c.limit && c.stat == COMFORT) problem->rules.targets = bit(COMFORT);
            problem->max_rounds = 50;
            // The placed piece must stay where it is.
            add_piece(*problem, {{0, 0, 1}}, APPEAL, 0);
            add_piece(*problem, {{0, 0, 1}}, c.stat, c.value);
            problem->rules.shape[1].utility = 1;
            place(*problem, 0, 1, 0);
            std::optional<Layout> best;
            std::atomic<int> progress{0};
            if (stopped) stop_latency(*problem, 0, best, progress);
            else best = checked_quick(*problem);
            CHECK(best);
            // A search that runs may rearrange the pieces when that scores better.
            const bool present = std::any_of(best->begin(), best->end(),
                                             [](const Placed& p) { return p.index == 1; });
            CHECK(present == c.added);
            CHECK(places_in_order(problem->rules, *best) && layout_allowed(problem->rules, *best));
            if (stopped) CHECK((*best)[0].index == 0 && (*best)[0].x == 1);
        }
    // Only utility pieces are added, and one may hang from another that comes later.
    auto problem = room(2, 2, bit(APPEAL), 0);
    add_piece(*problem, {{0, 0, 1}}, APPEAL, 0);
    add_piece(*problem, {{0, 0, 3}, {0, 1, 1}}, APPEAL, 0);
    add_piece(*problem, {{0, 0, 2}}, APPEAL, 0);
    problem->rules.shape[1].utility = problem->rules.shape[2].utility = 1;
    std::optional<Layout> best;
    std::atomic<int> progress{0};
    stop_latency(*problem, 0, best, progress);
    CHECK(best && best->size() == 2 && (*best)[0].index == 2 && (*best)[1].index == 1);
    CHECK(places_in_order(problem->rules, *best));
    // An overlay is never laid over a solid square.
    auto solid = room(1, 1, bit(APPEAL), 0);
    solid->rules.grid[0] = 1;
    add_piece(*solid, {{0, 0, 5}}, APPEAL, 0);
    solid->rules.shape[0].utility = 1;
    stop_latency(*solid, 0, best, progress);
    CHECK(best && best->empty());
}

void progress_moves() {
    auto problem = room(8, 4, bit(APPEAL), 0);
    for (int i = 0; i < 12; i++) add_piece(*problem, {{0, 0, 1}, {1, 0, 1}}, APPEAL, i);
    problem->max_rounds = 0;
    problem->seconds = 0.4;
    for (bool stopped : {false, true}) {
        std::atomic<bool> stop{false}, finished{false};
        std::atomic<int> progress{0};
        bool fell = false, between = false;
        std::thread watcher([&] {
            int last = 0;
            for (int polls = 0; !finished; polls++) {
                const int now = progress;
                fell |= now < last;
                between |= now > 0 && now < 1000;
                last = now;
                if (stopped && polls == 20) stop = true;
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        });
        quick_search(*problem, stop, [](const Layout&, Score) {}, progress);
        finished = true;
        watcher.join();
        CHECK(!fell && between);
        CHECK(stopped ? progress < 1000 : progress == 1000);
    }
    // A fixed number of rounds, or nothing that can be placed, also counts as finished.
    std::atomic<bool> stop{false};
    std::atomic<int> progress{0};
    problem->max_rounds = 3;
    problem->seconds = 60;
    quick_search(*problem, stop, [](const Layout&, Score) {}, progress);
    CHECK(progress == 1000);
    progress = 0;
    problem->rules.count = 0;
    quick_search(*problem, stop, [](const Layout&, Score) {}, progress);
    CHECK(progress == 1000);
}

// No layout meets the goal: show the closest one.
void unreachable_target() {
    auto problem = room(2, 1, bit(COMFORT), bit(COMFORT));
    problem->rules.base[COMFORT] = 2;
    add_piece(*problem, {{0, 0, 1}}, COMFORT, 1);
    add_piece(*problem, {{0, 0, 1}}, COMFORT, 3);
    place(*problem, 1, 0, 0);
    const auto best = checked_quick(*problem);
    CHECK(best && layout_score(problem->rules, *best).shortfall == 2);
}

void quick_starts_over_limit() {
    auto problem = room(2, 1, bit(APPEAL), 0);
    problem->rules.caps = bit(APPEAL);
    problem->rules.maximum[APPEAL] = 5;
    add_piece(*problem, {{0, 0, 1}}, APPEAL, 4);
    add_piece(*problem, {{0, 0, 1}}, APPEAL, 4);
    place(*problem, 0, 0, 0);
    place(*problem, 1, 1, 0);
    const auto best = checked_quick(*problem);
    CHECK(best && layout_score(problem->rules, *best).total == 4);
}

// An empty room can be the answer, and is not the same as finding nothing.
void quick_tells_empty_from_none() {
    auto problem = room(1, 1, bit(COMFORT), bit(COMFORT));
    add_piece(*problem, {{0, 0, 1}}, COMFORT, 3);
    place(*problem, 0, 0, 0);
    const auto empty = checked_quick(*problem);
    CHECK(empty && empty->empty());
    problem->rules.selected = bit(APPEAL);
    problem->rules.lower = 0;
    problem->rules.caps = bit(APPEAL);
    problem->rules.maximum[APPEAL] = 5;
    problem->rules.base[APPEAL] = 6;
    CHECK(!checked_quick(*problem));
}

// The placement rules in rules.h, which the mod itself also uses.
void rules_fits() {
    auto problem = room(4, 3, bit(APPEAL), 0);
    AFProblem& p = problem->rules;
    for (int x = 0; x < 4; x++) p.grid[x] = 2;
    add_piece(*problem, {{0, 0, 3}, {0, 1, 1}}, APPEAL, 1);
    AFShape& s = p.shape[0];
    CHECK(af_fits(&p, p.grid, &s, {0, 0, 1, 1, 1}));
    CHECK(!af_fits(&p, p.grid, &s, {0, 1, 1, 1, 1}));   // nothing to stand on
    CHECK(!af_fits(&p, p.grid, &s, {0, 0, 1, -1, 1}));  // upside down, so out of the room
    CHECK(!af_fits(&p, p.grid, &s, {4, 0, 1, 1, 1}));
    CHECK(!af_fits(&p, p.grid, &s, {0, 0, 2, 1, 1}));
    p.grid[4] = 6;
    CHECK(!af_fits(&p, p.grid, &s, {0, 0, 1, 1, 1}));
    // An overlay may go over a solid square but not over a surface or another overlay.
    p.grid[4] = 1;
    s.cells[1].value = 5;
    CHECK(af_fits(&p, p.grid, &s, {0, 0, 1, 1, 1}));
    p.grid[4] = 2;
    CHECK(!af_fits(&p, p.grid, &s, {0, 0, 1, 1, 1}));
}

// A table listed after the cup it holds: the order is found by placing what fits, repeatedly.
void rules_rebuild() {
    auto problem = room(1, 3, bit(APPEAL), 0);
    AFProblem& p = problem->rules;
    add_piece(*problem, {{0, 0, 3}, {0, 1, 1}}, APPEAL, 5);
    add_piece(*problem, {{0, 0, 2}}, APPEAL, 1);
    p.base[APPEAL] = 2;
    unsigned char grid[AF_CELLS];
    AFLayout layout = {};
    layout.placement[0] = {0, 0, 1, 1, 1};
    layout.placement[1] = {0, 0, 1, 1, 1};
    CHECK(af_rebuild(&p, &layout, grid, 0));
    CHECK(layout.used == 2 && layout.stats[APPEAL] == 8 && grid[0] == 2 && grid[1] == 1);
    layout.placement[1].used = 0;
    CHECK(!af_rebuild(&p, &layout, grid, 0));
    CHECK(layout.placement[0].used);
    CHECK(af_rebuild(&p, &layout, grid, 1));
    CHECK(!layout.placement[0].used && layout.used == 0 && layout.stats[APPEAL] == 2);
}

// Whatever holds up or shares squares with a fixed piece is fixed too.
void rules_dependencies() {
    auto problem = room(4, 3, bit(APPEAL), 0);
    add_piece(*problem, {{0, 0, 3}}, APPEAL, 0);
    add_piece(*problem, {{0, 0, 2}}, APPEAL, 0);
    add_piece(*problem, {{0, 0, 1}}, APPEAL, 0);
    AFLayout layout = {};
    layout.placement[0] = layout.placement[1] = {1, 1, 1, 1, 1};
    layout.placement[2] = {2, 1, 1, 1, 1};
    unsigned char fixed[AF_ITEMS] = {1};
    af_fix_dependencies(&problem->rules, &layout, fixed);
    CHECK(fixed[1] && !fixed[2]);
}

// The search never starts from an upside-down piece, nor from what one was holding up.
void rules_inverted() {
    auto problem = room(2, 2, bit(APPEAL), 0);
    AFProblem& p = problem->rules;
    add_piece(*problem, {{0, 0, 2}}, APPEAL, 1);
    add_piece(*problem, {{0, 0, 3}, {0, 1, 1}}, APPEAL, 5);
    add_piece(*problem, {{0, 0, 1}}, APPEAL, 2);
    AFLayout layout = {};
    layout.placement[0] = {0, 0, 1, -1, 1};
    layout.placement[1] = {0, 0, 1, 1, 1};
    layout.placement[2] = {1, 0, -1, 1, 1};
    unsigned char grid[AF_CELLS];
    CHECK(af_rebuild(&p, &layout, grid, 0) && layout.used == 3);
    af_drop_inverted(&p, &layout, grid);
    CHECK(!layout.placement[0].used && !layout.placement[1].used && layout.placement[2].used);
    CHECK(layout.used == 1 && layout.stats[APPEAL] == 2);
}

// The Min and Max boxes: what is typed, and a Max at or below the Min.
void rules_bounds_text() {
    double value;
    CHECK(af_parse_bound("", &value) == 0);
    CHECK(af_parse_bound("0", &value) == 1 && value == 0);
    CHECK(af_parse_bound("12.5", &value) == 1 && value == 12.5);
    CHECK(af_parse_bound("-1", &value) == 1 && value == -1);
    for (const char* bad : {".", "-", "-1000001", "1000001", "nan", "inf", "5junk"})
        CHECK(af_parse_bound(bad, &value) == -1);
    CHECK(af_correct_max(10, 5) == 11 && af_correct_max(10, 10) == 11 && af_correct_max(0, 0) == 1);
    CHECK(af_correct_max(10, 12) == 12 && af_correct_max(999999, 0) == 1000000);
}

void rules_validation() {
    auto problem = room(2, 2, bit(COMFORT) | bit(APPEAL), 0);
    AFProblem& p = problem->rules;
    add_piece(*problem, {{0, 0, 1}, {1, 0, 1}}, APPEAL, 1);
    CHECK(af_valid_problem(&p));
    auto refused = [&](auto change) {
        auto copy = std::make_unique<AFProblem>(p);
        change(*copy);
        return !af_valid_problem(copy.get());
    };
    CHECK(refused([](AFProblem& q) { q.width = 65; }));
    CHECK(refused([](AFProblem& q) { q.height = 0; }));
    CHECK(refused([](AFProblem& q) { q.count = AF_ITEMS + 1; }));
    CHECK(refused([](AFProblem& q) { q.selected = 0; }));
    CHECK(refused([](AFProblem& q) { q.selected = 32; }));
    CHECK(refused([](AFProblem& q) { q.targets = bit(HEALTH); }));
    CHECK(refused([](AFProblem& q) { q.caps = bit(HEALTH); }));
    CHECK(refused([](AFProblem& q) { q.lower = bit(HEALTH); }));
    CHECK(refused([](AFProblem& q) { q.minimum[0] = NAN; }));
    CHECK(refused([](AFProblem& q) { q.maximum[0] = -1000001; }));
    CHECK(refused([](AFProblem& q) { q.base[APPEAL] = NAN; }));
    CHECK(refused([](AFProblem& q) { q.grid[3] = 9; }));
    CHECK(refused([](AFProblem& q) { q.shape[0].count = 0; }));
    CHECK(refused([](AFProblem& q) { q.shape[0].stats[APPEAL] = NAN; }));
    CHECK(refused([](AFProblem& q) { q.shape[0].cells[1] = q.shape[0].cells[0]; }));
    CHECK(refused([](AFProblem& q) { q.shape[0].cells[0].x = 24; }));
    CHECK(refused([](AFProblem& q) { q.shape[0].cells[0].value = 6; }));
    // With both bounds set, Max must be above Min.
    p.targets = p.caps = bit(COMFORT);
    p.minimum[COMFORT] = -6;
    p.maximum[COMFORT] = -1;
    CHECK(af_valid_problem(&p));
    p.maximum[COMFORT] = -6;
    CHECK(!af_valid_problem(&p));
}

}  // namespace

// Give a test's name as the argument to run only that one.
int main(int argc, char** argv) {
    main_thread = true;
#define TEST(name) {#name, name}
    const std::pair<const char*, void (*)()> tests[] = {
    TEST(goal_lowered_defaults_to_zero),
    TEST(goal_lowered_max),
    TEST(goal_raised_min_is_target),
    TEST(goal_total),
    TEST(goal_limits),
    TEST(goal_exact_edges),
    TEST(read_round_trip),
    TEST(read_reports_any_failure),
    TEST(placements_group_identical_pieces),
    TEST(quick_never_worse),
    TEST(quick_valid),
    TEST(quick_stacks_furniture),
    TEST(quick_reaches_targets),
    TEST(quick_leaves_out_harmful),
    TEST(quick_stops),
    TEST(stop_during_listing),
    TEST(stop_during_search),
    TEST(listing_stops_within_a_shape),
    TEST(stop_during_large_shapes),
    TEST(time_up_during_listing),
    TEST(utility_pass_is_limited),
    TEST(progress_during_listing),
    TEST(found_throwing_is_reported),
    TEST(workers_failing_is_reported),
    TEST(utility_added_last),
    TEST(progress_moves),
    TEST(unreachable_target),
    TEST(quick_starts_over_limit),
    TEST(quick_tells_empty_from_none),
    TEST(rules_fits),
    TEST(rules_rebuild),
    TEST(rules_dependencies),
    TEST(rules_inverted),
    TEST(rules_bounds_text),
    TEST(rules_validation),
    };
    int ran = 0;
    for (const auto& [name, test] : tests)
        if (argc < 2 || std::string(argv[1]) == name) {
            test();
            ran++;
        }
    CHECK(ran > 0);
    std::printf("PASS: %d tests\n", ran);
}
