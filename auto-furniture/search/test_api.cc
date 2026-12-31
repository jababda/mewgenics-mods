// Tests of the C interface and its background search. AFProblem is several MB and
// AFSearchView about 40 KB, so both live on the heap.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <thread>
#include "search_api.h"
#include "search_hooks.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>

#define CHECK(condition) \
    do { if (!(condition)) { std::printf("FAIL line %d: %s\n", __LINE__, #condition); std::exit(1); } } while (0)

namespace {

enum { COMFORT, APPEAL = 4 };

using Clock = std::chrono::steady_clock;

double ms_since(Clock::time_point begin) {
    return std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
}

void pause_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

struct Case {
    AFProblem problem;
    AFLayout current;
};

// A 16x7 room above a floor, with `count` pieces of 24 kinds that stand on a surface.
std::unique_ptr<Case> room(int count) {
    auto c = std::make_unique<Case>();
    AFProblem& p = c->problem;
    p.width = 16;
    p.height = 8;
    for (int x = 0; x < p.width; x++) p.grid[x] = 2;
    p.selected = 1u << APPEAL;
    p.count = count;
    for (int i = 0; i < count; i++) {
        AFShape& shape = p.shape[i];
        const int kind = i % 24, width = 1 + kind % 3, height = 1 + kind % 2;
        for (int x = 0; x < width; x++) {
            shape.cells[shape.count++] = {static_cast<unsigned char>(x), 0, 3};
            for (int y = 1; y <= height; y++) {
                shape.cells[shape.count++] = {static_cast<unsigned char>(x), static_cast<unsigned char>(y),
                                              static_cast<unsigned char>(y == height ? 2 : 1)};
                shape.solid++;
            }
        }
        shape.stats[APPEAL] = 1 + kind % 5;
    }
    return c;
}

// Puts piece 0, one wide and one high, on the floor at the left.
void place_first(Case& c) { c.current.placement[0] = {0, 0, 1, 1, 1}; }

std::unique_ptr<AFSearchView> look() {
    auto view = std::make_unique<AFSearchView>();
    std::memset(view.get(), 0xAB, sizeof(AFSearchView));
    af_search_view(view.get());
    return view;
}

bool all_zero(const AFSearchView& view) {
    const auto* bytes = reinterpret_cast<const unsigned char*>(&view);
    for (size_t i = 0; i < sizeof(view); i++)
        if (bytes[i]) return false;
    return true;
}

std::unique_ptr<AFSearchView> finished() {
    const auto begin = Clock::now();
    for (;;) {
        auto view = look();
        if (!view->running) return view;
        CHECK(ms_since(begin) < 20000);
        pause_ms(2);
    }
}

// The view's layout can be placed, keeps the limits, and its numbers belong to it.
void check_layout(const AFProblem& p, const AFSearchView& view) {
    CHECK(view.has_layout);
    auto copy = std::make_unique<AFLayout>(view.best);
    auto grid = std::make_unique<unsigned char[]>(AF_CELLS);
    CHECK(af_rebuild(&p, copy.get(), grid.get(), 0));
    CHECK(af_allowed(&p, copy->stats));
    CHECK(copy->used == view.best.used);
    for (int j = 0; j < AF_STATS; j++) CHECK(copy->stats[j] == view.best.stats[j]);
    for (int i = 0; i < AF_ITEMS; i++) CHECK(!view.best.placement[i].used || view.best.placement[i].sy == 1);
    CHECK(view.total == af_total(&p, copy->stats));
    CHECK(view.shortfall == af_shortfall(&p, copy->stats));
}

void settings(double seconds, int threads = 0, void (*at)(SearchPoint) = nullptr) {
    search_settings = {seconds, threads, at};
}

// The process's threads, and how many of them run below normal priority.
void count_threads(int& all, int& below) {
    all = below = 0;
    const HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    CHECK(list != INVALID_HANDLE_VALUE);
    THREADENTRY32 entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Thread32First(list, &entry); more; more = Thread32Next(list, &entry)) {
        if (entry.th32OwnerProcessID != GetCurrentProcessId()) continue;
        const HANDLE thread = OpenThread(THREAD_QUERY_INFORMATION, FALSE, entry.th32ThreadID);
        if (!thread) continue;  // it ended meanwhile
        DWORD code = 0;
        if (GetExitCodeThread(thread, &code) && code == STILL_ACTIVE) {
            all++;
            below += GetThreadPriority(thread) == THREAD_PRIORITY_BELOW_NORMAL;
        }
        CloseHandle(thread);
    }
    CloseHandle(list);
}

void search_finds_a_layout() {
    auto c = room(60);
    place_first(*c);
    settings(0.5);
    CHECK(af_search_begin(&c->problem, &c->current));
    // The arguments were copied, so the caller may reuse them at once.
    auto kept = std::make_unique<Case>(*c);
    std::memset(c.get(), 0, sizeof(Case));
    auto first = look();
    CHECK(first->running && !first->failed);
    auto view = finished();
    CHECK(!view->failed);
    CHECK(view->progress == 1000);
    CHECK(view->layouts >= 2);
    CHECK(view->total > 20);
    check_layout(kept->problem, *view);
    af_search_abandon();
    CHECK(all_zero(*look()));
}

void throw_at_searching(SearchPoint point) {
    if (point == SearchPoint::searching) throw std::bad_alloc();
}

// An allowed current layout is the first best; one over a hard limit is never shown.
void current_layout_is_first_best_if_allowed() {
    auto c = room(1);
    place_first(*c);
    settings(5, 1, throw_at_searching);
    CHECK(af_search_begin(&c->problem, &c->current));
    auto view = finished();
    CHECK(view->failed && view->layouts == 1 && view->total == 1);
    CHECK(view->best.placement[0].used && view->best.used == 1);
    check_layout(c->problem, *view);
    c->problem.caps = 1u << APPEAL;
    CHECK(af_search_begin(&c->problem, &c->current));
    view = finished();
    CHECK(view->failed && !view->has_layout && !view->layouts);
    // The search itself then finds the empty room, which is within the cap.
    settings(0.1, 1);
    CHECK(af_search_begin(&c->problem, &c->current));
    view = finished();
    CHECK(!view->failed && view->has_layout && !view->best.used && !view->total);
}

void stop_keeps_the_best() {
    auto c = room(2048);
    settings(60);
    CHECK(af_search_begin(&c->problem, &c->current));
    pause_ms(1000);
    CHECK(look()->running);
    const auto begin = Clock::now();
    af_search_stop();
    auto view = finished();
    const double took = ms_since(begin);
    std::printf("  stop took %.0f ms\n", took);
    CHECK(took < 250);
    CHECK(!view->failed && view->progress < 1000);
    CHECK(view->total > 0);
    check_layout(c->problem, *view);
    CHECK(look()->layouts == view->layouts);
    af_search_abandon();
}

void abandon_hides_everything() {
    auto c = room(200);
    place_first(*c);
    settings(60);
    CHECK(af_search_begin(&c->problem, &c->current));
    pause_ms(100);
    CHECK(look()->has_layout);
    af_search_abandon();
    CHECK(all_zero(*look()));
    pause_ms(100);
    CHECK(all_zero(*look()));
    af_search_stop();
    af_search_abandon();
    CHECK(all_zero(*look()));
}

// Threads running once the abandoned searches have had time to end.
bool threads_fall_to(int baseline) {
    const auto begin = Clock::now();
    int all = 0, below = 0;
    do {
        count_threads(all, below);
        if (all <= baseline && !below) return true;
        pause_ms(10);
    } while (ms_since(begin) < 5000);
    std::printf("  %d threads, %d below normal, baseline %d\n", all, below, baseline);
    return false;
}

void restarts_leave_nothing_behind() {
    int baseline = 0, below = 0;
    count_threads(baseline, below);
    CHECK(!below);
    auto c = room(300);
    place_first(*c);
    settings(60);
    for (int i = 0; i < 50; i++) {
        c->problem.base[COMFORT] = i;  // marks the search that a layout came from
        CHECK(af_search_begin(&c->problem, &c->current));
        if (i % 5 == 0) pause_ms(20);
        auto view = look();
        CHECK(view->running);
        CHECK(!view->has_layout || view->best.stats[COMFORT] == i);
    }
    pause_ms(200);
    auto view = look();
    CHECK(view->has_layout && view->best.stats[COMFORT] == 49);
    af_search_stop();
    view = finished();
    CHECK(view->best.stats[COMFORT] == 49);
    check_layout(c->problem, *view);
    af_search_abandon();
    CHECK(threads_fall_to(baseline));
}

void search_threads_are_below_normal() {
    int baseline = 0, below = 0;
    count_threads(baseline, below);
    auto c = room(60);
    settings(60, 3);
    CHECK(af_search_begin(&c->problem, &c->current));
    pause_ms(300);
    int all = 0;
    count_threads(all, below);
    CHECK(below == 4);  // the background thread and its three searching threads
    CHECK(GetThreadPriority(GetCurrentThread()) == THREAD_PRIORITY_NORMAL);
    af_search_abandon();
    CHECK(threads_fall_to(baseline));
    const unsigned half = std::thread::hardware_concurrency() / 2;
    const int expected = static_cast<int>(half < 1 ? 1 : half > 12 ? 12 : half);
    settings(60);
    CHECK(af_search_begin(&c->problem, &c->current));
    pause_ms(300);
    count_threads(all, below);
    CHECK(below == expected + 1);
    af_search_abandon();
    CHECK(threads_fall_to(baseline));
}

void nothing_movable_finishes_at_once() {
    settings(5);
    for (int full = 0; full < 2; full++) {
        // No pieces at all, or pieces in a room with no free square.
        auto c = room(full ? 20 : 0);
        if (full)
            for (int i = c->problem.width; i < c->problem.width * c->problem.height; i++) c->problem.grid[i] = 1;
        const auto begin = Clock::now();
        CHECK(af_search_begin(&c->problem, &c->current));
        auto view = finished();
        CHECK(ms_since(begin) < 100);
        CHECK(!view->failed && view->progress == 1000);
        CHECK(view->layouts == 1 && !view->best.used);
        check_layout(c->problem, *view);
    }
    af_search_abandon();
}

// A utility piece is added after the search and does not change the score.
void final_result_reaches_the_view() {
    auto c = room(2);
    place_first(*c);
    AFShape& box = c->problem.shape[1];
    box.utility = 1;
    box.stats[APPEAL] = 0;
    settings(0.2, 2);
    CHECK(af_search_begin(&c->problem, &c->current));
    auto view = finished();
    CHECK(!view->failed);
    CHECK(view->best.used == 2 && view->total == 1);
    CHECK(view->layouts == 2);
    check_layout(c->problem, *view);
    af_search_abandon();
}

void throw_at_found(SearchPoint point) {
    if (point == SearchPoint::found) throw std::bad_alloc();
}

void throw_at_starting(SearchPoint point) {
    if (point == SearchPoint::starting) throw std::bad_alloc();
}

void failures_are_reported() {
    auto c = room(60);
    place_first(*c);
    settings(0.3, 0, throw_at_found);
    CHECK(af_search_begin(&c->problem, &c->current));
    auto view = finished();
    CHECK(view->failed);
    check_layout(c->problem, *view);
    CHECK(view->total >= 1);
    // A search that cannot start leaves nothing, not even the earlier one.
    settings(0.3, 0, throw_at_starting);
    CHECK(!af_search_begin(&c->problem, &c->current));
    CHECK(all_zero(*look()));
    settings(0.3);
    CHECK(!af_search_begin(nullptr, &c->current));
    CHECK(!af_search_begin(&c->problem, nullptr));
    c->problem.width = 1000;
    CHECK(!af_search_begin(&c->problem, &c->current));
    CHECK(all_zero(*look()));
}

// The game calls these once a frame, so even the worst call must be short.
void calls_never_wait() {
    auto c = room(2048);
    place_first(*c);
    auto view = std::make_unique<AFSearchView>();
    settings(60);
    double begin_ms = 0, view_ms = 0, stop_ms = 0, abandon_ms = 0;
    auto timed = [](double& worst, auto call) {
        const auto begin = Clock::now();
        call();
        const double took = ms_since(begin);
        if (took > worst) worst = took;
    };
    auto begin = [&] { CHECK(af_search_begin(&c->problem, &c->current)); };
    begin();
    for (int round = 0; round < 10; round++) {
        timed(begin_ms, begin);  // over a running search
        for (int i = 0; i < 50; i++) {
            timed(view_ms, [&] { af_search_view(view.get()); });
            pause_ms(2);
        }
        timed(stop_ms, [] { af_search_stop(); });
        timed(abandon_ms, [] { af_search_abandon(); });
        begin();
        pause_ms(30);
    }
    af_search_abandon();
    std::printf("  worst ms: begin %.2f view %.2f stop %.2f abandon %.2f\n", begin_ms, view_ms, stop_ms, abandon_ms);
    CHECK(begin_ms < 20 && view_ms < 20 && stop_ms < 20 && abandon_ms < 20);
}

}  // namespace

#define TEST(name) {#name, name}

int main() {
    const struct { const char* name; void (*run)(); } tests[] = {
        TEST(search_finds_a_layout),
        TEST(current_layout_is_first_best_if_allowed),
        TEST(stop_keeps_the_best),
        TEST(abandon_hides_everything),
        TEST(restarts_leave_nothing_behind),
        TEST(search_threads_are_below_normal),
        TEST(nothing_movable_finishes_at_once),
        TEST(final_result_reaches_the_view),
        TEST(failures_are_reported),
        TEST(calls_never_wait),
    };
    for (const auto& test : tests) {
        std::printf("%s\n", test.name);
        std::fflush(stdout);
        test.run();
    }
    std::printf("all interface tests passed\n");
}
