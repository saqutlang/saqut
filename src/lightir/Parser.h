// Parser for the .lir text format. A "dumb" parser: it reads what is written and does no type inference.
// Format = the output of print(Module); print -> parse -> print gives the same text (verified in tests).
// Semantic checks (scope, type agreement, terminators) are verify()'s job.
#pragma once

#include "lightir/IR.h"

#include <memory>
#include <string>

namespace saqut::lir {

struct ParseOptions {
    std::string moduleName = "module";
    // if true: every instruction without a given location (@file:line:column) gets its own
    // place in the .lir file and the .lir file is added to the table -> gdb steps through the .lir.
    bool lirLinesAsDebug = false;
    std::string filePath; // for lirLinesAsDebug
};

// Returns nullptr on failure; `error` is in the form "line:column: message".
std::unique_ptr<Module> parse(const std::string &text, const ParseOptions &opts, std::string &error);

} // namespace saqut::lir
