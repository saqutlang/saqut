// `saqut ir --why`: LLVM's optimization remarks by source line, instead of the code.
#pragma once

#include "backend/PerfMap.h"
#include "backend/Remarks.h"

#include <set>
#include <string>
#include <vector>

namespace saqut::driver {

struct WhyScope {
    std::vector<std::string> files;  // the program's own source files; other files are not shown
    std::set<std::string> functions; // symbols; empty: every function (`--fn` narrows it)
};

// Sorted by file and line; a message stands once on a line.
void printWhy(const std::vector<backend::Remark> &remarks, const WhyScope &scope,
              const backend::SourceNames &names);

} // namespace saqut::driver
