// Compiler driver: runs the type checker, then the HIR emitter, then the HeavyIR verifier
// (issue #312). A verifier failure is a compiler bug and is reported as an internal error.
#include "compiler/Compiler.h"

#include "compiler/HirEmitter.h"
#include "compiler/TypeChecker.h"

#include <exception>

namespace saqut::compiler {

std::unique_ptr<hir::Module> compileProgram(const std::vector<SourceModule> &modules,
                                            frontend::DiagnosticSink &sink) {
    size_t errorsBefore = sink.errorCount();
    TypedProgram program;
    for (size_t i = 0; i < modules.size(); ++i) {
        auto scope = std::make_unique<ModuleScope>();
        scope->index = i;
        scope->file = modules[i].file;
        scope->unit = modules[i].unit;
        scope->isStandard = modules[i].isStandard;
        program.modules.push_back(std::move(scope));
    }
    for (size_t i = 0; i < modules.size(); ++i)
        for (const auto &[node, target] : modules[i].imports)
            program.modules[i]->importTargets[node] = program.modules[target].get();
    TypeChecker checker(sink, program);
    checker.check();
    if (sink.errorCount() > errorsBefore)
        return nullptr;
    const frontend::SyntaxNode &unit = *modules[0].unit;
    auto module = std::make_unique<hir::Module>(modules[0].file->name());
    try {
        HirEmitter emitter(program, *module);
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
