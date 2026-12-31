// How good a room's stats are for the player's goal.
#pragma once
// rules.h still holds the mod's old search, whose unused functions clang would report.
// This is the only place the search includes it from.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../rules.h"
#pragma GCC diagnostic pop

struct Score {
    int shortfall, total;
    // Lower shortfall wins, then higher total.
    bool better(const Score& other) const;
};

// False if the stats break a hard limit.
bool allowed(const AFProblem& problem, const double stats[AF_STATS]);
Score score(const AFProblem& problem, const double stats[AF_STATS]);
