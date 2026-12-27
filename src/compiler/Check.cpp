// checkProgram: builds the module scopes and runs the type checker (issue #312).
#include "compiler/Compiler.h"
#include "support/CompilerMutation.h"

#include "compiler/EditorDiagnostics.h"

#include "compiler/TypeChecker.h"
#include "compiler/check/DeadCode.h"
#include "compiler/TypeTable.h"
#include "compiler/Warnings.h"

namespace saqut::compiler {

namespace {

void buildModuleScopes(const std::vector<SourceModule> &modules, TypedProgram &program) {
    for (size_t i = 0; i < modules.size(); ++i) {
        auto scope = std::make_unique<ModuleScope>();
        scope->index = i;
        scope->file = modules[i].file;
        scope->unit = modules[i].unit;
        scope->isStandard = modules[i].isStandard;
        scope->importedAt = modules[i].importedAt;
        scope->tree = modules[i].tree;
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

CheckedProgram checkProgram(SourceSet sources, frontend::DiagnosticSink diagnostics,
                            CheckOptions options) {
    CheckedProgram checked(std::move(sources), std::move(diagnostics));
    buildModuleScopes(checked.sources_.modules, *checked.program_);
    if (checked.sources_.modules.empty() ||
        (checked.hasErrors() &&
         (!options.editor || compilerMutation() == 280))) // mutation 280: broken is not checked
        return checked;
    checked.program_->editor = options.editor;
    checked.program_->lazyStandard = options.lazyStandard && !options.editor;
    checked.program_->wantsWarnings = options.editor || options.warnings;
    checked.program_->wholeFileSet = options.wholeFileSet;
    // the errors so far come from loading; warnings are not counted, the sink may drop them
    // mutation 623: a warning of loading counts as a syntax error
    size_t loading = compilerMutation() == 623 ? checked.diagnostics_.diagnostics().size()
                                               : checked.diagnostics_.errorCount();
    TypeTable::Use use(*checked.types_);
    TypeChecker checker(checked.diagnostics_, *checked.program_);
    checker.check();
    // a file that did not parse may hide the very read or use that is looked for
    if (checked.program_->wantsWarnings && loading == 0)
        warnDeadCode(*checked.program_);
    if (options.editor)
        checked.diagnostics_ = withoutFollowUps(checked.sources_, checked.diagnostics_, loading);
    if (!checked.program_->warnings.empty() &&
        !(options.warningsNeedCleanProgram && checked.hasErrors()))
        checked.diagnostics_ =
            withWarnings(checked.diagnostics_, std::move(checked.program_->warnings));
    return checked;
}

} // namespace saqut::compiler
