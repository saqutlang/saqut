// The ownership rule of the thread boundary (DECISIONS.md K-120/18, 24): a flow analysis per
// function.
#pragma once

#include "compiler/ProgramInfo.h"
#include "frontend/Diagnostic.h"

namespace saqut::compiler {

// Checks every `send` / `spawn` argument and every use of a moved local; fills `program.transfers`.
// Runs on a program without type errors.
void checkOwnership(TypedProgram &program, frontend::DiagnosticSink &sink);

} // namespace saqut::compiler
