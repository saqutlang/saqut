// Quick fixes for what a diagnostic's hint asks to be done: add the `;`, remove an unused import,
// handle an ignored `Result`.
#pragma once

#include "language/Analysis.h"

#include <llvm/Support/JSON.h>

#include <string>

namespace saqut::language {

// `actions` (an array) with the fixes for the diagnostics on the lines of [begin, end] added.
llvm::json::Value withHintActions(llvm::json::Value actions, const Analysis &analysis,
                                  const frontend::SourceFile &file, size_t begin, size_t end,
                                  const std::string &uri);

} // namespace saqut::language
