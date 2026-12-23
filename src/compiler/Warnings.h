// How the warnings of the type checker join the other diagnostics.
#pragma once

#include "frontend/Diagnostic.h"

#include <vector>

namespace saqut::compiler {

// `diagnostics` with `warnings` (all of one file) placed by source position. The errors keep their
// order, and a warning never takes an error's place under the sink's limit: warnings that do not
// fit are left out.
frontend::DiagnosticSink withWarnings(const frontend::DiagnosticSink &diagnostics,
                                      std::vector<frontend::Diagnostic> warnings);

} // namespace saqut::compiler
