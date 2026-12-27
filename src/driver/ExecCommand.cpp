// Check, find the type of the last value, check again with the printing and run.
#include "driver/ExecCommand.h"
#include "support/CompilerMutation.h"

#include "compiler/Compiler.h"
#include "compiler/ProgramInfo.h"
#include "driver/ExecProgram.h"
#include "driver/HirDriver.h"
#include "driver/LibraryFolders.h"
#include "driver/ModuleLoader.h"
#include "driver/SqtDriver.h"

#include <cstdio>

namespace saqut::driver {

namespace {

// One reading of the text. With `type` the last value is printed as that type; without it the
// program is checked as written and `found` receives the type of the last value, if any.
struct Compilation {
    std::unique_ptr<ExecProgram> program; // outlives what is checked and emitted
    std::unique_ptr<compiler::CheckedProgram> checked;
};

Compilation check(const std::string &text, const compiler::Ty *type, compiler::Ty *found,
                  bool &hasValue) {
    Compilation result;
    frontend::DiagnosticSink sink;
    result.program = std::make_unique<ExecProgram>(text, sink);
    const frontend::SyntaxNode *value = result.program->value();
    hasValue = value != nullptr;
    if (type && value)
        result.program->printValue(*type);
    ModuleLoader loader(sink);
    loader.loadParsed("<exec>", result.program->takeFile(), result.program->takeTree());
    result.checked = std::make_unique<compiler::CheckedProgram>(
        compiler::checkProgram(loader.takeSources(), std::move(sink)));
    if (found && value && !result.checked->hasErrors()) {
        auto typed = result.checked->program().types.find(value);
        if (typed != result.checked->program().types.end())
            *found = typed->second;
    }
    return result;
}

// The one diagnostic that would name the code around the text: a `return` of the wrong type.
frontend::DiagnosticSink inTheTextsWords(const frontend::DiagnosticSink &sink) {
    constexpr std::string_view kWrapper = "function `exec text` returns Result<int>";
    frontend::DiagnosticSink renamed;
    for (frontend::Diagnostic diagnostic : sink.diagnostics()) {
        if (diagnostic.message.starts_with(kWrapper))
            diagnostic.message.replace(0, kWrapper.size(),
                                       "`return` in exec text gives the exit code, an int");
        renamed.report(std::move(diagnostic));
    }
    return renamed;
}

} // namespace

int execCommand(const std::string &text, const backend::JitOptions &options, bool dumpLIR,
                bool timing, const std::vector<std::string> &arguments) {
    compiler::Ty type = compiler::Ty::Void;
    bool hasValue = false;
    Compilation first = check(text, nullptr, &type, hasValue);
    Compilation *compilation = &first;
    Compilation second;
    if (hasValue && !first.checked->hasErrors()) {
        // the types are interned per check, so the first one stays alive while its type is used
        second = check(text, &type, nullptr, hasValue);
        compilation = &second;
    }
    const compiler::CheckedProgram &checked = *compilation->checked;
    bool errorsOnly = compilerMutation() != 1436; // as `run` (K-195)
    printDiagnostics(inTheTextsWords(checked.diagnostics()), checked.sources(), errorsOnly);
    if (checked.hasErrors())
        return 1;
    frontend::DiagnosticSink internal;
    std::unique_ptr<hir::Module> module =
        compiler::emitProgram(checked, internal, options.debugger);
    printDiagnostics(internal, checked.sources(), errorsOnly);
    if (module == nullptr)
        return 1;
    applyRcOpt(*module, options);
    searchLibrariesFor(""); // no program file: only the system's and the compiler's libraries
    return runModule(*module, options, dumpLIR, timing, arguments);
}

} // namespace saqut::driver
