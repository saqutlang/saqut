// A breakpoint on every line of a program: each verified line that the program runs must be hit.
// Which lines run is found without the engine's line resolution (sweep.cpp).
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace saqut::debugger {

struct SweepResult {
    std::vector<std::string> failures;
    size_t executed = 0, verified = 0, hit = 0;
    int code = -1;
    std::string out;       // under the engine
    std::string oracleOut; // under the line recorder
};

SweepResult sweepBreakpoints(const std::string &program);

} // namespace saqut::debugger
