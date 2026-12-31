// The layout search: find a good layout for the goal in a few seconds.
#pragma once
#include <atomic>
#include <functional>
#include <optional>
#include "goal.h"
#include "problem.h"

struct SearchResult {
    std::optional<Layout> best;
    bool failed;  // something went wrong, such as running out of memory; best is still usable
};

// Searches from problem.current for problem.seconds on problem.threads threads, then adds
// unused utility pieces to free space for at most 0.25 s. Setting stop ends the search early; the
// utility pieces are still added. Returns the best allowed layout in placing order, or nothing
// if no layout within the hard limits was found (an empty Layout means "place nothing").
// found is called for each strict improvement, from one thread at a time.
// Its threads run at the priority of the thread that calls it.
// Never throws. If anything is thrown inside, by found as well, failed is set and best is the
// best layout found before that.
// progress (start it at 0) rises with the time used and is 1000 once the search is over; it
// stays below that if stopped. While the search runs only the threads doing the work write
// it, so it stops moving if they do.
SearchResult quick_search(const Problem& problem, const std::atomic<bool>& stop,
                          const std::function<void(const Layout&, Score)>& found,
                          std::atomic<int>& progress);
