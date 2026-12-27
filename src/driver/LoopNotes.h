// The notes of `run` and `check` about loops LLVM could not make fast (DECISIONS.md K-186): of
// LLVM's remarks only those that point at one of the places of LoopSites.h, in the words of what
// to change.
#pragma once

#include "backend/Remarks.h"
#include "driver/LoopSites.h"

#include <string>
#include <vector>

namespace saqut::driver {

struct LoopNote {
    std::string file;
    SourcePlace at;
    frontend::DiagnosticCode code;
    std::string message, hint;
};

// Sorted by file and place; each value of a loop once.
std::vector<LoopNote> loopNotes(const std::vector<backend::Remark> &remarks,
                                const std::vector<LoopSite> &sites);

// `file:line:column: note: message [Code]` and the hint, on stderr.
void printLoopNotes(const std::vector<LoopNote> &notes);

} // namespace saqut::driver
