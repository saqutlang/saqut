// Which locals are still read after a `send` / `spawn` (DECISIONS.md K-121/14): a backward walk of
// one function body.
#pragma once

#include "compiler/ProgramInfo.h"

namespace saqut::compiler {

// Fills `program.liveAfter` for every send and spawn call in `body`.
void recordLiveness(TypedProgram &program, const frontend::SyntaxNode &body);

} // namespace saqut::compiler
