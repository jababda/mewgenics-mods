// For test_api.cc only: what a test may change about a search. The mod never touches these.
#pragma once

enum class SearchPoint {
    starting,   // in af_search_begin, before the search thread exists
    searching,  // on the search thread, after the current layout is in the view
    found,      // on a searching thread, after a new layout has been offered to the view
};

struct SearchSettings {
    double seconds;
    int threads;              // 0 means half the processor's
    void (*at)(SearchPoint);  // may be null; what it throws stands for a failure there
};

// Read by af_search_begin only, so changing it does not disturb a search already running.
extern SearchSettings search_settings;
