#include "problem.h"

#include <charconv>
#include <cmath>
#include <cstring>
#include <sstream>
#include <stdexcept>

namespace {

// Far above any game value, and small enough that sums of stats still fit in an int.
constexpr double MAX_STAT = 100000, MAX_BOUND = 1000000;

// One input line, taken apart word by word. Anything unexpected throws.
class Line {
  public:
    Line(std::istream& in, const std::string& keyword) {
        std::string text, word;
        if (!std::getline(in, text)) throw std::runtime_error("input ended early");
        std::istringstream split(text);
        while (split >> word) words_.push_back(word);
        if (!keyword.empty() && this->word() != keyword) fail("expected " + keyword);
    }

    std::string word() {
        if (next_ >= words_.size()) fail("line is too short");
        return words_[next_++];
    }

    double number(double low, double high) {
        const std::string text = word();
        const char* end = text.data() + text.size();
        double value = 0;
        auto [stop, error] = std::from_chars(text.data(), end, value);
        if (error != std::errc() || stop != end || !std::isfinite(value) || value < low || value > high)
            fail("bad number " + text);
        return value;
    }

    // Checked before narrowing, so 257 can never turn into 1 in a byte field.
    int whole(double low, double high) {
        const double value = number(low, high);
        if (value != std::floor(value)) fail("not a whole number");
        return static_cast<int>(value);
    }

    void done() {
        if (next_ != words_.size()) fail("line is too long");
    }

  private:
    [[noreturn]] void fail(const std::string& why) const { throw std::runtime_error(why); }

    std::vector<std::string> words_;
    size_t next_ = 0;
};

void read_piece(std::istream& in, AFShape& shape, AFPlacement& placement) {
    Line line(in, "");
    shape.utility = line.whole(0, 1);
    for (double& stat : shape.stats) stat = line.whole(-MAX_STAT, MAX_STAT);
    const int used = line.whole(0, 1);
    const int x = line.whole(-MAX_BOUND, MAX_BOUND);
    const int y = line.whole(-MAX_BOUND, MAX_BOUND);
    const int sx = line.whole(-1, 1);
    // An unplaced piece has no meaningful position, so its placement stays zero.
    if (used) {
        if (sx == 0) throw std::runtime_error("placed piece without a direction");
        placement = {x, y, sx, 1, 1};
    }
    shape.count = line.whole(1, 576);
    for (int i = 0; i < shape.count; i++) {
        AFCell& cell = shape.cells[i];
        cell.x = static_cast<unsigned char>(line.whole(0, 23));
        cell.y = static_cast<unsigned char>(line.whole(0, 23));
        cell.value = static_cast<unsigned char>(line.whole(1, 5));
        // Same meaning as in the mod: squares the piece takes up.
        if (cell.value <= 2 || cell.value == 5) shape.solid++;
    }
    line.done();
}

void read_lines(std::istream& in, Problem& problem) {
    AFProblem& rules = problem.rules;
    {
        Line line(in, "AF1");
        line.done();
    }
    {
        Line line(in, "limits");
        problem.threads = line.whole(1, 256);
        problem.seconds = line.number(0.001, 86400);
        problem.quick_seconds = line.number(0, 86400);
        line.done();
    }
    {
        Line line(in, "grid");
        rules.width = line.whole(1, 64);
        rules.height = line.whole(1, 64);
        line.done();
    }
    for (int y = 0; y < rules.height; y++) {
        Line line(in, "");
        for (int x = 0; x < rules.width; x++)
            rules.grid[y * rules.width + x] = static_cast<unsigned char>(line.whole(0, 8));
        line.done();
    }
    {
        Line line(in, "base");
        for (double& stat : rules.base) stat = line.whole(-MAX_BOUND, MAX_BOUND);
        line.done();
    }
    {
        Line line(in, "goal");
        rules.selected = line.whole(0, AF_ALL_STATS);
        rules.lower = line.whole(0, AF_ALL_STATS);
        rules.targets = line.whole(0, AF_ALL_STATS);
        rules.caps = line.whole(0, AF_ALL_STATS);
        line.done();
    }
    {
        Line line(in, "min");
        for (double& bound : rules.minimum) bound = line.number(-MAX_BOUND, MAX_BOUND);
        line.done();
    }
    {
        Line line(in, "max");
        for (double& bound : rules.maximum) bound = line.number(-MAX_BOUND, MAX_BOUND);
        line.done();
    }
    {
        Line line(in, "pieces");
        rules.count = line.whole(0, AF_ITEMS);
        line.done();
    }
    for (int i = 0; i < rules.count; i++) read_piece(in, rules.shape[i], problem.current.placement[i]);
    Line line(in, "end");
    line.done();
}

// The stats and piece count of the layout the player has now.
void total_current(Problem& problem) {
    AFLayout& current = problem.current;
    std::memcpy(current.stats, problem.rules.base, sizeof(current.stats));
    for (int i = 0; i < problem.rules.count; i++) {
        if (!current.placement[i].used) continue;
        current.used++;
        for (int j = 0; j < AF_STATS; j++) current.stats[j] += problem.rules.shape[i].stats[j];
    }
}

}  // namespace

bool read_problem(std::istream& in, Problem& problem, std::string& error) {
    // Not "problem = {}": that would build a several-MB temporary on the stack.
    std::memset(&problem, 0, sizeof(problem));
    try {
        read_lines(in, problem);
    } catch (const std::runtime_error& failure) {
        error = failure.what();
        return false;
    }
    if (!af_valid_problem(&problem.rules)) {
        error = "problem breaks the rules";
        return false;
    }
    total_current(problem);
    return true;
}
