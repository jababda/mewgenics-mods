// Quick start: find a good layout in a few seconds, for the exact search to start from.
#pragma once
#include <atomic>
#include <functional>
#include <optional>
#include "goal.h"
#include "problem.h"

// Searches from problem.current for problem.quick_seconds, or until stop is set, on
// problem.threads threads. Returns the best allowed layout in placing order, or nothing
// if no layout within the hard limits was found (an empty Layout means "place nothing").
// found is called for each strict improvement, from one thread at a time.
std::optional<Layout> quick_search(const Problem& problem, const std::atomic<bool>& stop,
                                   const std::function<void(const Layout&, Score)>& found);
