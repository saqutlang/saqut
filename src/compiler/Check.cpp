// checkProgram: builds the module scopes and runs the type checker (issue #312).
#include "compiler/Compiler.h"

#include "compiler/TypeChecker.h"
#include "compiler/TypeTable.h"

namespace saqut::compiler {

namespace {

void buildModuleScopes(const std::vector<SourceModule> &modules, TypedProgram &program) {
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
}

} // namespace

CheckedProgram::CheckedProgram(SourceSet sources, frontend::DiagnosticSink diagnostics)
    : sources_(std::move(sources)), types_(std::make_unique<TypeTable>()),
      program_(std::make_unique<TypedProgram>()), diagnostics_(std::move(diagnostics)) {}

CheckedProgram::CheckedProgram(CheckedProgram &&) noexcept = default;
CheckedProgram &CheckedProgram::operator=(CheckedProgram &&) noexcept = default;
CheckedProgram::~CheckedProgram() = default;

CheckedProgram checkProgram(SourceSet sources, frontend::DiagnosticSink diagnostics) {
    CheckedProgram checked(std::move(sources), std::move(diagnostics));
    buildModuleScopes(checked.sources_.modules, *checked.program_);
    if (checked.hasErrors())
        return checked;
    TypeTable::Use use(*checked.types_);
    TypeChecker checker(checked.diagnostics_, *checked.program_);
    checker.check();
    return checked;
}

} // namespace saqut::compiler
