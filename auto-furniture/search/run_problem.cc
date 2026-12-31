// Test tool: reads an AF1 file (see problem.h), searches, and prints one "index x y sx" line
// per placed piece in placing order, then "done", or "none" if no layout keeps the limits.
#include <cstdio>
#include <fstream>
#include <memory>
#include "quick.h"

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: run_problem <file>\n");
        return 2;
    }
    std::ifstream in(argv[1]);
    auto problem = std::make_unique<Problem>();
    std::string error = "cannot open the file";
    if (!in || !read_problem(in, *problem, error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    std::atomic<bool> stop{false};
    std::atomic<int> progress{0};
    const auto [best, failed] = quick_search(*problem, stop, [](const Layout&, Score) {}, progress);
    if (failed) std::fprintf(stderr, "error: the search failed partway\n");
    if (!best) {
        std::puts("none");
        return failed;
    }
    for (const Placed& placed : *best) std::printf("%d %d %d %d\n", placed.index, placed.x, placed.y, placed.sx);
    std::puts("done");
    return failed;
}
