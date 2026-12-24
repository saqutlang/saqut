// emitProgram: the HIR emitter, then the HeavyIR verifier (issue #312). A verifier failure is a
// compiler bug and is reported as an internal error.
#include "compiler/Compiler.h"

#include "compiler/HirEmitter.h"
#include "compiler/TypeTable.h"

#include <exception>
#include <stdexcept>

namespace saqut::compiler {

std::unique_ptr<hir::Module> emitProgram(const CheckedProgram &checked,
                                         frontend::DiagnosticSink &sink, bool forDebugger) {
    if (checked.hasErrors())
        throw std::logic_error("emitProgram: the program has errors");
    const SourceModule &entry = checked.sources().modules[0];
    auto internalError = [&](const std::string &what) {
        sink.error(frontend::DiagnosticCode::NotSupportedYet, entry.unit->span,
                   "internal compiler error: " + what);
        return nullptr;
    };
    auto module = std::make_unique<hir::Module>(entry.file->name());
    TypeTable emitted(&checked.types()); // the checked result stays as it is
    TypeTable::Use use(emitted);
    try {
        HirEmitter emitter(checked.program(), *module, forDebugger);
        emitter.emit();
    } catch (const std::exception &failure) {
        return internalError(failure.what());
    }
    std::vector<std::string> errors = hir::verify(*module);
    if (!errors.empty())
        return internalError("the generated HeavyIR failed verification: " + errors[0]);
    return module;
}

} // namespace saqut::compiler
