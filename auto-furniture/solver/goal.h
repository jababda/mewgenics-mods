// How good a room's stats are for the player's goal.
#pragma once
#include "../rules.h"

struct Score {
    int shortfall, total;
    // Lower shortfall wins, then higher total.
    bool better(const Score& other) const;
};

// False if the stats break a hard limit.
bool allowed(const AFProblem& problem, const double stats[AF_STATS]);
Score score(const AFProblem& problem, const double stats[AF_STATS]);
