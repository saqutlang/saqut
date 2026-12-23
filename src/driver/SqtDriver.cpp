// .sqt driver (issue #312): read -> parse (frontend) -> compile (type check + HeavyIR) -> rc-opt
// -> JIT. Errors are printed as `path:line:column: error: message [Code]` on stderr.
#include "driver/SqtDriver.h"

#include "compiler/Compiler.h"
#include "driver/HirDriver.h"
#include "driver/HirSource.h"
#include "driver/ModuleLoader.h"
#include "driver/OutputFile.h"
#include "frontend/Diagnostic.h"
#include "support/CompilerMutation.h"

#include <cstdio>

namespace saqut::driver {

namespace {

// Each diagnostic is printed against the file its span points into.
void printDiagnostics(const frontend::DiagnosticSink &sink, const compiler::SourceSet &sources) {
    for (const frontend::Diagnostic &diagnostic : sink.diagnostics()) {
        const frontend::SourceFile *file = sources.fileById(diagnostic.span.file);
        if (file == nullptr)
            file = sources.fileById(0);
        std::fprintf(stderr, "%s\n", frontend::formatDiagnostic(diagnostic, *file).c_str());
    }
}

// Load, check and emit; the trees and the typed program are gone when the program runs. 0 and a
// module, or the exit code of a program that never runs. `files` receives the program's own files.
int compileFile(const char *path, std::unique_ptr<hir::Module> &module,
                std::vector<std::string> *files = nullptr) {
    frontend::DiagnosticSink sink;
    ModuleLoader loader(sink);
    if (!loader.load(path)) {
        std::fprintf(stderr, "saqut: cannot open file '%s': %s\n", path,
                     loader.entryError().c_str());
        return 2;
    }
    compiler::CheckedProgram checked =
        compiler::checkProgram(loader.takeSources(), std::move(sink));
    printDiagnostics(checked.diagnostics(), checked.sources());
    if (files != nullptr)
        for (const compiler::SourceModule &source : checked.sources().modules)
            if (!source.isStandard)
                files->push_back(source.file->name());
    if (checked.hasErrors())
        return 1;
    frontend::DiagnosticSink internal;
    module = compiler::emitProgram(checked, internal);
    printDiagnostics(internal, checked.sources());
    return module == nullptr ? 1 : 0;
}

} // namespace

int sqtRun(const char *path, const backend::JitOptions &options, bool dumpLIR, bool timing,
           bool dumpHir, const std::vector<std::string> &arguments) {
    std::unique_ptr<hir::Module> module;
    if (int code = compileFile(path, module))
        return code; // the program never runs when there is a compile error
    if (dumpHir) {
        std::fputs(hir::print(*module).c_str(), stdout);
        std::fflush(stdout);
    }
    applyRcOpt(*module, options);
    if (options.dumpHirOptimized) {
        std::fputs(hir::print(*module).c_str(), stdout);
        std::fflush(stdout);
    }
    return runModule(*module, options, dumpLIR, timing, arguments);
}

int sqtCheck(const char *path) {
    std::unique_ptr<hir::Module> module;
    if (int code = compileFile(path, module))
        return code;
    // mutation 460: a program without `main` passes the check
    return compilerMutation() == 460 || checkEntryPoint(*module) ? 0 : 1;
}

int sqtBuild(const char *path, const backend::JitOptions &options, const char *outPath) {
    if (!checkOutputPath(outPath, {path}))
        return 2;
    std::unique_ptr<hir::Module> module;
    std::vector<std::string> files;
    if (int code = compileFile(path, module, &files))
        return code;
    if (!checkOutputPath(outPath, files)) // an imported file is a source too
        return 2;
    applyRcOpt(*module, options);
    return buildModule(*module, options, outPath);
}

int sqtDebugRun(const char *path, const std::vector<std::string> &arguments, void (*beforeMain)()) {
    std::unique_ptr<hir::Module> module;
    if (int code = compileFile(path, module))
        return code;
    backend::JitOptions options;
    options.optLevel = 0;
    options.debugger = true;
    return runModuleForDebugger(*module, options, arguments, beforeMain);
}

} // namespace saqut::driver
