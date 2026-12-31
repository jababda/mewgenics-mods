// The room problem as the solver receives it, and the text that carries it.
#pragma once
#include <istream>
#include <string>
#include <vector>
#include "../rules.h"

// AFProblem is several MB, so always keep a Problem on the heap (std::make_unique).
struct Problem {
    AFProblem rules;
    AFLayout current;
    int threads;
    double seconds, quick_seconds;
};

struct Placed { int index, x, y, sx; };
using Layout = std::vector<Placed>;

// Reads protocol AF1 up to and including "end"; later lines stay in the stream.
// On failure returns false and puts the reason in error.
bool read_problem(std::istream& in, Problem& problem, std::string& error);
