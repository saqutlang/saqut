// The compiler entry point (issue #312): syntax tree -> type check -> HeavyIR. Diagnostics go to
// the sink; a null result means at least one error was reported (nothing is emitted then).
#pragma once

#include "frontend/Diagnostic.h"
#include "frontend/SourceFile.h"
#include "frontend/SyntaxTree.h"
#include "heavyir/HIR.h"

#include <memory>

namespace saqut::compiler {

std::unique_ptr<hir::Module> compileProgram(const frontend::SourceFile &file,
                                            const frontend::SyntaxNode &unit,
                                            frontend::DiagnosticSink &sink);

} // namespace saqut::compiler
