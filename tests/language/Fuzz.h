// The robustness sweep of the editor checking: every file cut at token boundaries, and with tokens
// deleted or doubled. A crash or a hang names the failing case.
#pragma once

#include <string>
#include <vector>

namespace saqut::language::testing {

struct FuzzOptions {
    size_t cutsPerFile = 0;      // 0: every token boundary
    size_t mutationsPerFile = 0; // token deletions and doublings (seeded, repeatable)
    size_t queryEvery = 1;       // ask the queries at every n-th case; the others are only checked
};

struct FuzzCounts {
    size_t files = 0, sampledFiles = 0, cuts = 0, mutations = 0, queried = 0;
};

FuzzCounts fuzzFiles(const std::vector<std::string> &paths, const FuzzOptions &options);

} // namespace saqut::language::testing
