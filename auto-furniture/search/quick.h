// The layout search: find a good layout for the goal in a few seconds.
#pragma once
#include <atomic>
#include <functional>
#include <optional>
#include "goal.h"
#include "problem.h"

// Searches from problem.current for problem.seconds on problem.threads threads, then adds
// unused utility pieces to free space. Setting stop ends the search early; the utility pieces
// are still added. Returns the best allowed layout in placing order, or nothing if no layout
// within the hard limits was found (an empty Layout means "place nothing").
// found is called for each strict improvement, from one thread at a time.
// progress (start it at 0) rises to 1000 with the time used, and stays below that if stopped.
// The search threads write it, so it stops moving if they do.
std::optional<Layout> quick_search(const Problem& problem, const std::atomic<bool>& stop,
                                   const std::function<void(const Layout&, Score)>& found,
                                   std::atomic<int>& progress);
