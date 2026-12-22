// Editor checking (DECISIONS.md K-136): a file with syntax errors is type checked anyway, and what
// only follows from the broken places is dropped from the diagnostics.
#pragma once

#include "compiler/Compiler.h"

#include <cstddef>

namespace saqut::compiler {

// `all`: the first `loading` diagnostics come from loading (read and syntax errors) and are kept.
frontend::DiagnosticSink withoutFollowUps(const SourceSet &sources,
                                          const frontend::DiagnosticSink &all, size_t loading);

} // namespace saqut::compiler
