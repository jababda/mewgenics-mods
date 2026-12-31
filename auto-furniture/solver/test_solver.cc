// Solver tests. AFProblem is several MB, so problems live on the heap.
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include "goal.h"
#include "problem.h"

#define CHECK(condition) \
    do { if (!(condition)) { std::printf("FAIL line %d: %s\n", __LINE__, #condition); std::exit(1); } } while (0)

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
    "limits 4 120 5\n"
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
    CHECK(problem->threads == 4 && problem->seconds == 120 && problem->quick_seconds == 5);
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
    CHECK(rejected(with("limits 4 120 5", "limits 0 120 5")));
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

}  // namespace

int main() {
    goal_lowered_defaults_to_zero();
    goal_lowered_max();
    goal_raised_min_is_target();
    goal_total();
    goal_limits();
    goal_exact_edges();
    read_round_trip();
    read_reports_any_failure();
    std::printf("PASS: goals and problem reading\n");
}
