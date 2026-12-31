// The room problem as the search receives it, and a text form of it used only by tests.
//
// AF1 text: one item per line, words separated by spaces, whole numbers unless noted.
//   AF1
//   limits <threads> <seconds>                  seconds may be a fraction
//   grid <width> <height>                       1 to 64 each
//   <height lines of width room values 0-8>     bottom row first
//   base <5 stats>                              Comfort Stimulation Health Mutation Appeal
//   goal <selected> <lower> <targets> <caps>    bit masks, bit 0 = Comfort ... bit 4 = Appeal
//   min <5 numbers>                             may be fractions
//   max <5 numbers>                             may be fractions
//   pieces <count>
//   <count piece lines: utility(0/1) 5 stats used(0/1) x y sx n, then n times "x y value">
//   end
// used, x, y and sx say where the piece stands now; sx is 1, or -1 when mirrored. A piece's
// squares are offsets 0 to 23 with value 1 to 5.
#pragma once
#include <istream>
#include <string>
#include <vector>
#include "goal.h"

// AFProblem is several MB, so always keep a Problem on the heap (std::make_unique).
struct Problem {
    AFProblem rules;
    AFLayout current;
    int threads;
    double seconds;
    int max_rounds;  // search rounds per thread; 0 means no limit. Set by tests only.
};

struct Placed { int index, x, y, sx; };
using Layout = std::vector<Placed>;

// Reads AF1 text up to and including "end"; later lines stay in the stream.
// On failure returns false and puts the reason in error.
bool read_problem(std::istream& in, Problem& problem, std::string& error);
