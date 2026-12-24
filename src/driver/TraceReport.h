// The table of `build --trace`: stages, slowest LLVM passes, slowest functions; 80 columns.
#pragma once

#include <string>
#include <vector>

namespace saqut::driver {

struct TraceRow {
    std::string name;
    std::string place; // "file:line", "std" or empty
    double milliseconds = 0;
};

struct Trace {
    double total = 0; // of the whole build; every percentage is of this
    std::vector<TraceRow> stages, passes, functions; // passes, functions: slowest first
};

// Colored only on a terminal without NO_COLOR; bars of '#' where the locale is not UTF-8.
void printTrace(const Trace &trace);

} // namespace saqut::driver
