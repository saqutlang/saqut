// Parser for .hir. A "dumb" parser: it reads what is written and does no type inference.
// It only resolves names (type, field name -> index, function, block, $variable).
// Semantic checks are verify()'s job.
#pragma once

#include "heavyir/HIR.h"

#include <memory>
#include <string>

namespace saqut::hir {

struct ParseOptions {
    std::string moduleName = "module";
};

// Returns nullptr on failure; error = "line:column: message"
std::unique_ptr<Module> parse(const std::string &text, const ParseOptions &opts,
                              std::string &error);

} // namespace saqut::hir
