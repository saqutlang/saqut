// Where in the user's loops stands a value that LLVM may have to read again on every turn although
// the user can copy it in front of the loop: a field or a global `let` (DECISIONS.md K-186). Read
// from the checked syntax tree; LLVM's remarks are matched against it (LoopNotes.h). A call that
// blocks vectorizing and an early exit are not looked for: on real programs no change the user
// could make for them was faster.
#pragma once

#include "compiler/Compiler.h"

#include <string>
#include <utility>
#include <vector>

namespace saqut::driver {

using SourcePlace = std::pair<unsigned, unsigned>; // line, column

struct LoopSite {
    struct Value {
        SourcePlace at;
        std::string text;
    };
    std::string file; // canonical path
    SourcePlace begin, end;
    std::vector<Value> reads; // fields and global `let`s that stay the same, no call in the loop
    bool contains(SourcePlace at) const { return begin <= at && at <= end; }
};

// The loops of the user's files that hold at least one such value.
std::vector<LoopSite> loopSites(const compiler::CheckedProgram &checked);

} // namespace saqut::driver
