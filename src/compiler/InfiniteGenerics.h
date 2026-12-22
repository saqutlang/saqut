// Generics that would need endlessly many copies (monomorphization, DECISIONS.md K-41).
#pragma once

#include "compiler/ProgramInfo.h"
#include "frontend/Diagnostic.h"

namespace saqut::compiler {

// Reports the first use that makes the set of copies infinite; true: there is one. Sees the structs
// and classes once their names are known, and the generic functions and their calls once checked.
bool rejectInfiniteGenerics(const TypedProgram &program, frontend::DiagnosticSink &sink);

} // namespace saqut::compiler
