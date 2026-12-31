// The search behind a C interface. Each search has one Session, shared by the thread running
// it and by the interface. Abandoning or beginning again only lets go of the Session: the
// thread ends by itself, and what it finds can no longer be seen. So nothing here ever waits.
#include "goal.h"  // first: it includes rules.h
#include "search_api.h"

#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include "problem.h"
#include "quick.h"
#include "search_hooks.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

SearchSettings search_settings{5, 0, nullptr};

namespace {

struct Session {
    std::mutex mutex;    // guards view; held only to copy
    AFSearchView view{};  // all but progress, which is read from below
    std::atomic<bool> stop{false};
    std::atomic<int> progress{0};
};

// What only the search thread uses. Several MB, so it lives on the heap and goes when the
// search ends, which may be long before the Session does.
struct Work {
    Problem problem;
    AFLayout candidate;  // the layout being checked, so that checking needs no memory
    unsigned char grid[AF_CELLS];
    void (*at)(SearchPoint);

    void reach(SearchPoint point) const { if (at) at(point); }

    // Puts the candidate in the view if it can be placed, keeps the hard limits, is no worse
    // than the one there and differs from it.
    void offer_candidate(Session& session) {
        const AFProblem& rules = problem.rules;
        if (!af_rebuild(&rules, &candidate, grid, 0) || !af_allowed(&rules, candidate.stats)) return;
        const Score found = score(rules, candidate.stats);
        const std::lock_guard<std::mutex> lock(session.mutex);
        AFSearchView& view = session.view;
        if (view.has_layout && (Score{view.shortfall, view.total}.better(found) ||
                                !memcmp(view.best.placement, candidate.placement, sizeof(candidate.placement))))
            return;
        view.best = candidate;
        view.has_layout = 1;
        view.shortfall = found.shortfall;
        view.total = found.total;
        view.layouts++;
    }

    void offer(Session& session, const Layout& layout) {
        memset(&candidate, 0, sizeof(candidate));
        for (const Placed& placed : layout) {
            if (placed.index < 0 || placed.index >= problem.rules.count || candidate.placement[placed.index].used)
                return;
            candidate.placement[placed.index] = {placed.x, placed.y, placed.sx, 1, 1};
        }
        offer_candidate(session);
    }

    void offer_current(Session& session) {
        memset(&candidate, 0, sizeof(candidate));
        for (int i = 0; i < problem.rules.count; i++) {
            const AFPlacement& spot = problem.current.placement[i];
            if (!spot.used) continue;
            // An upside-down piece is never suggested, so such a layout cannot be the best.
            if (spot.sy != 1) return;
            candidate.placement[i] = {spot.x, spot.y, spot.sx, 1, 1};
        }
        offer_candidate(session);
    }
};

void run(Session& session, Work& work) {
    // Below the game's own threads. quick_search's threads take the same priority.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    bool failed = false;
    try {
        work.offer_current(session);
        work.reach(SearchPoint::searching);
        const SearchResult result = quick_search(work.problem, session.stop,
                                                 [&](const Layout& layout, Score) {
                                                     work.offer(session, layout);
                                                     work.reach(SearchPoint::found);
                                                 },
                                                 session.progress);
        failed = result.failed;
        // The result can hold utility pieces that no call to found showed.
        if (result.best) work.offer(session, *result.best);
    } catch (...) {
        failed = true;
    }
    try {
        // After the last layout, so whoever sees the search over has seen that one.
        const std::lock_guard<std::mutex> lock(session.mutex);
        session.view.failed = failed;
        session.view.running = 0;
    } catch (...) {
    }
}

struct Interface {
    std::shared_ptr<Session> session;  // the current search, if any
    AFSearchView seen;                 // the last view of it that could be copied
};

// Never destroyed: when the game exits, Windows ends the search threads wherever they are,
// and destroying a Session whose lock such a thread held would not be safe.
Interface& held() {
    static Interface* const interface_ = new Interface();
    return *interface_;
}

int thread_count() {
    const unsigned half = std::thread::hardware_concurrency() / 2;
    return half < 1 ? 1 : half > 12 ? 12 : static_cast<int>(half);
}

}  // namespace

extern "C" {

int af_search_begin(const AFProblem* problem, const AFLayout* current) {
    af_search_abandon();
    try {
        // The search relies on a valid problem; a bad one could crash rather than throw.
        if (!problem || !current || !af_valid_problem(problem)) return 0;
        const SearchSettings settings = search_settings;
        auto session = std::make_shared<Session>();
        session->view.running = 1;
        // Not make_unique, which would zero several MB only for them to be overwritten.
        std::unique_ptr<Work> work(new Work);
        work->problem.rules = *problem;
        work->problem.current = *current;
        work->problem.threads = settings.threads ? settings.threads : thread_count();
        work->problem.seconds = settings.seconds;
        work->problem.max_rounds = 0;
        work->at = settings.at;
        work->reach(SearchPoint::starting);
        Interface& interface_ = held();
        std::thread([session, work = std::move(work)] { run(*session, *work); }).detach();
        memset(&interface_.seen, 0, sizeof(interface_.seen));
        interface_.seen.running = 1;
        interface_.session = std::move(session);
        return 1;
    } catch (...) {
        return 0;
    }
}

void af_search_stop(void) {
    try {
        if (const auto& session = held().session) session->stop = true;
    } catch (...) {
    }
}

void af_search_abandon(void) {
    try {
        std::shared_ptr<Session>& session = held().session;
        if (session) session->stop = true;
        session.reset();
    } catch (...) {
    }
}

void af_search_view(AFSearchView* view) {
    if (!view) return;
    try {
        Interface& interface_ = held();
        if (Session* session = interface_.session.get()) {
            // Never waits: if the search thread is writing, the last copy is returned again.
            if (session->mutex.try_lock()) {
                interface_.seen = session->view;
                session->mutex.unlock();
            }
            *view = interface_.seen;
            view->progress = session->progress;
            return;
        }
    } catch (...) {
    }
    memset(view, 0, sizeof(*view));
}

}  // extern "C"
