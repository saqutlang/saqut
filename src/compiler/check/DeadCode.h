// The warnings about code that does nothing: a local that is never read, an imported name nobody
// uses and statements that cannot be reached (DECISIONS.md K-186). They read the syntax tree; only
// the type of a local comes from the checker. Where in doubt they stay silent.
#pragma once

#include "compiler/ProgramInfo.h"

namespace saqut::compiler {

// Whether dropping an unread value of this type cannot be seen: a class, a handle or a channel
// may do work when it goes away (or when it is made).
bool isInertType(Ty type);

void warnUnusedLocals(TypedProgram &program, const frontend::SyntaxNode &unit);
void warnUnusedImports(TypedProgram &program, const frontend::SyntaxNode &unit);
void warnUnreachableCode(TypedProgram &program, const frontend::SyntaxNode &unit);

// All of the above, for the files whose warnings are shown: the entry file, and with `check` the
// user's imported files too.
void warnDeadCode(TypedProgram &program);

} // namespace saqut::compiler
