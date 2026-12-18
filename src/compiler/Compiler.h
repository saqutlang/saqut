// The compiler entry point (issue #312): syntax tree -> type check -> HeavyIR. Diagnostics go to
// the sink; a null result means at least one error was reported (nothing is emitted then).
#pragma once

#include "frontend/Diagnostic.h"
#include "frontend/SourceFile.h"
#include "frontend/SyntaxTree.h"
#include "heavyir/HIR.h"

#include <memory>
#include <unordered_map>
#include <vector>

namespace saqut::compiler {

// One parsed file (DECISIONS.md K-45: one file is one module).
struct SourceModule {
    const frontend::SourceFile *file = nullptr;
    const frontend::SyntaxNode *unit = nullptr;
    // A file of the embedded standard library (std/*.sqt, DECISIONS.md K-78): it may define
    // members (`self` parameter) and call hidden primitives; no other file may.
    bool isStandard = false;
    // Import node -> index of the imported file in the module list. An import whose file could
    // not be read is absent (the loader reported it).
    std::unordered_map<const frontend::SyntaxNode *, size_t> imports;
};

// `modules[0]` is the entry file; the others are the files it imports, directly or not.
std::unique_ptr<hir::Module> compileProgram(const std::vector<SourceModule> &modules,
                                            frontend::DiagnosticSink &sink);

} // namespace saqut::compiler
