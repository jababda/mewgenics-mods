#include <cstdio>
#include <iostream>
#include <memory>
#include "problem.h"

int main() {
    auto problem = std::make_unique<Problem>();
    std::string error;
    if (!read_problem(std::cin, *problem, error)) {
        std::printf("done error %s\n", error.c_str());
        return 1;
    }
}
