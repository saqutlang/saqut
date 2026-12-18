// The order the globals are initialized in, and the use-before-initialization analysis
// (DECISIONS.md L-11.3-11.5). Frontend only: nothing of it reaches the backend.
#pragma once

#include "compiler/ProgramInfo.h"
#include "frontend/Diagnostic.h"

namespace saqut::compiler {

// Fills TypedProgram::globals (modules in import dependency order, each file in source order) and
// reports every global whose initializer reads, directly or through the functions it calls, a
// global that is not initialized yet.
void analyzeInitialization(TypedProgram &program, frontend::DiagnosticSink &sink);

} // namespace saqut::compiler
