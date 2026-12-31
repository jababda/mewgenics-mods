// The rules live in rules.h so the mod scores layouts exactly as the solver does.
#include "goal.h"

bool Score::better(const Score& other) const {
    return shortfall != other.shortfall ? shortfall < other.shortfall : total > other.total;
}

bool allowed(const AFProblem& problem, const double stats[AF_STATS]) {
    return af_allowed(&problem, stats) != 0;
}

Score score(const AFProblem& problem, const double stats[AF_STATS]) {
    return {af_shortfall(&problem, stats), af_total(&problem, stats)};
}
