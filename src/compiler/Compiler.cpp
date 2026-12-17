// Compiler driver: runs the type checker, then the HIR emitter, then the HeavyIR verifier
// (issue #312). A verifier failure is a compiler bug and is reported as an internal error.
#include "compiler/Compiler.h"

#include "compiler/HirEmitter.h"
#include "compiler/TypeChecker.h"

#include <exception>

namespace saqut::compiler {

std::unique_ptr<hir::Module> compileProgram(const frontend::SourceFile &file,
                                            const frontend::SyntaxNode &unit,
                                            frontend::DiagnosticSink &sink) {
    size_t errorsBefore = sink.errorCount();
    TypedProgram program;
    TypeChecker checker(file, sink, program);
    checker.check(unit);
    if (sink.errorCount() > errorsBefore)
        return nullptr;
    auto module = std::make_unique<hir::Module>(file.name());
    try {
        HirEmitter emitter(file, program, *module);
        emitter.emit();
    } catch (const std::exception &failure) {
        sink.error(frontend::DiagnosticCode::NotSupportedYet, unit.span,
                   std::string("internal compiler error: ") + failure.what());
        return nullptr;
    }
    std::vector<std::string> errors = hir::verify(*module);
    if (!errors.empty()) {
        sink.error(frontend::DiagnosticCode::NotSupportedYet, unit.span,
                   "internal compiler error: the generated HeavyIR failed verification: " +
                       errors[0]);
        return nullptr;
    }
    return module;
}

} // namespace saqut::compiler
