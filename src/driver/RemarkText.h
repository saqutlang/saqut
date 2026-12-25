// One LLVM optimization remark in plain words, for `ir --why`.
#pragma once

#include "backend/PerfMap.h"
#include "backend/Remarks.h"

#include <optional>
#include <string>

namespace saqut::driver {

struct RemarkText {
    bool positive = false; // LLVM did something (`+`), or could not (`-`)
    std::string text;
    unsigned width = 0; // of a vectorized loop
};

// Empty: a remark that says nothing about the source. A message that is not known here is shown in
// LLVM's own words.
std::optional<RemarkText> remarkText(const backend::Remark &remark,
                                     const backend::SourceNames &names);

} // namespace saqut::driver
