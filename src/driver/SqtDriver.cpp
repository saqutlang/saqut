// .sqt driver (issue #312): read -> parse (frontend) -> compile (type check + HeavyIR) -> rc-opt
// -> JIT. Errors are printed as `path:line:column: error: message [Code]` on stderr.
#include "driver/SqtDriver.h"
#include "lab/Findings.h"
#include "lab/Plan.h"

#include "compiler/Compiler.h"
#include "compiler/ProgramInfo.h"
#include "driver/HirDriver.h"
#include "driver/HirSource.h"
#include "driver/ImportHint.h"
#include "driver/LibraryFolders.h"
#include "driver/LoopNotes.h"
#include "driver/ModuleLoader.h"
#include "driver/OutputFile.h"
#include "driver/SourceNames.h"
#include "frontend/Diagnostic.h"
#include "support/CompileClock.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

namespace saqut::driver {

namespace {

// The program's own files that could be imported into `importer`, with their names. Only what is
// loaded already: no directory is read.
struct LoadedFiles {
    std::vector<std::vector<ModuleName>> names;
    std::vector<ModuleFile> files; // sorted by path, as the editor lists them
};

LoadedFiles loadedFiles(const compiler::SourceSet &sources, uint32_t importer) {
    std::vector<std::pair<std::string, std::vector<ModuleName>>> found;
    for (const compiler::SourceModule &module : sources.modules)
        if (!module.isStandard && module.file->id() != importer &&
            compilerMutation() != 645) // mutation 645: the program's own files are not looked at
            found.emplace_back(std::filesystem::weakly_canonical(module.file->name()).string(),
                               moduleNames(*module.file, *module.unit));
    std::sort(found.begin(), found.end(),
              [](const auto &a, const auto &b) { return a.first < b.first; });
    LoadedFiles result;
    result.names.reserve(found.size()); // `files` points into it
    for (auto &[path, names] : found) {
        result.names.push_back(std::move(names));
        result.files.push_back({path, &result.names.back()});
    }
    return result;
}

// Says where an undefined name comes from when a standard module or another file of the program
// has it (driver/ImportHint.h).
frontend::Diagnostic withImportHint(frontend::Diagnostic diagnostic,
                                    const compiler::SourceSet &sources) {
    std::optional<MissingName> missing = missingName(diagnostic);
    uint32_t id = diagnostic.span.file;
    if (missing && diagnostic.suggestion.empty() && id < sources.modules.size() &&
        !sources.modules[id].isStandard &&
        !declaresOrImports(*sources.modules[id].unit, missing->name) &&
        compilerMutation() != 533) { // mutation 533: the command line gives no hint
        std::string importer =
            std::filesystem::weakly_canonical(sources.modules[id].file->name()).string();
        diagnostic.suggestion = importHint(
            missing->name, importSources(*missing, importer, loadedFiles(sources, id).files));
    }
    return diagnostic;
}

// What the `extern` blocks of the program load, each once, as the line `build` writes. A library
// only `optional` blocks name is loaded if the program asks for it.
void noteLibraries(const compiler::TypedProgram &program, std::vector<std::string> &libraries) {
    for (bool optional : {false, true})
        for (const auto &library : program.externLibraries) {
            // mutation 1377: a library the program cannot reach is listed
            if (library.optional != optional || (!library.used && compilerMutation() != 1377))
                continue;
            std::string text;
            for (const std::string &name : library.names)
                text += (text.empty() ? "" : " or ") + name;
            // mutation 1378: what goes with the library is not said
            if (compilerMutation() != 1378)
                text += library.note;
            std::string required = "needs at run time: " + text;
            // mutation 1093: an optional library is listed as a needed one
            std::string line =
                optional && compilerMutation() != 1093 ? "optional at run time: " + text : required;
            if (std::find(libraries.begin(), libraries.end(), required) == libraries.end() &&
                std::find(libraries.begin(), libraries.end(), line) == libraries.end())
                libraries.push_back(line);
        }
}

} // namespace

// Each diagnostic is printed against the file its span points into.
void printDiagnostics(const frontend::DiagnosticSink &sink, const compiler::SourceSet &sources) {
    for (const frontend::Diagnostic &diagnostic : sink.diagnostics()) {
        const frontend::SourceFile *file = sources.fileById(diagnostic.span.file);
        if (file == nullptr)
            file = sources.fileById(0);
        std::fprintf(
            stderr, "%s\n",
            frontend::formatDiagnostic(withImportHint(diagnostic, sources), *file).c_str());
    }
}

int sqtCompile(const char *path, std::unique_ptr<hir::Module> &module,
               std::vector<std::string> *files, CheckerWarnings warnings, bool forDebugger,
               std::vector<std::string> *libraries, bool checkOnly,
               const std::function<void(const compiler::CheckedProgram &)> &inspect) {
    frontend::DiagnosticSink sink;
    ModuleLoader loader(sink);
    // tests/std_bodies.sh: every body of the standard library is parsed and checked
    bool lazyStandard = std::getenv("SAQUT_CHECK_ALL_STD") == nullptr;
    if (lazyStandard)
        loader.deferStandardBodies();
    bool loaded;
    {
        StageTimer timer(CompileStage::Parse);
        loaded = loader.load(path);
    }
    if (!loaded) {
        std::fprintf(stderr, "saqut: cannot open file '%s': %s\n", path,
                     loader.entryError().c_str());
        return 2;
    }
    compiler::CheckOptions options;
    // mutation 572: every command warns
    options.warnings = warnings != CheckerWarnings::Hidden || compilerMutation() == 572;
    options.warningsNeedCleanProgram = warnings != CheckerWarnings::Always;
    options.lazyStandard = lazyStandard;
    options.wholeFileSet = checkOnly;
    compiler::CheckedProgram checked = [&] {
        StageTimer timer(CompileStage::Check);
        return compiler::checkProgram(loader.takeSources(), std::move(sink), options);
    }();
    printDiagnostics(checked.diagnostics(), checked.sources());
    if (files != nullptr)
        for (const compiler::SourceModule &source : checked.sources().modules)
            if (!source.isStandard)
                files->push_back(source.file->name());
    if (checked.hasErrors())
        return 1;
    if (inspect)
        inspect(checked);
    if (libraries != nullptr)
        noteLibraries(checked.program(), *libraries);
    frontend::DiagnosticSink internal;
    {
        StageTimer timer(CompileStage::Lower);
        module = compiler::emitProgram(checked, internal, forDebugger);
    }
    printDiagnostics(internal, checked.sources());
    return module == nullptr ? 1 : 0;
}

int sqtRun(const char *path, const backend::JitOptions &options, bool dumpLIR, bool timing,
           bool dumpHir, const std::vector<std::string> &arguments) {
    std::unique_ptr<hir::Module> module;
    // mutation 1019: `run` does not warn
    CheckerWarnings warnings =
        compilerMutation() == 1019 ? CheckerWarnings::Hidden : CheckerWarnings::IfNoErrors;
    // LLVM's notes about loops: only in an optimized run, and only for a program that has a place
    // one could be about, so that every other run compiles as it did
    std::vector<LoopSite> sites;
    bool noted = options.optLevel > 0 && !options.debugger &&
                 compilerMutation() != 1278; // mutation 1278: `run` has no notes
    auto readSites = [&](const compiler::CheckedProgram &checked) {
        if (noted)
            sites = loopSites(checked);
    };
    if (int code = sqtCompile(path, module, nullptr, warnings, options.debugger, nullptr, false,
                              readSites))
        return code; // the program never runs when there is a compile error
    if (dumpHir) {
        std::fputs(hir::print(*module).c_str(), stdout);
        std::fflush(stdout);
    }
    searchLibrariesFor(path);
    applyRcOpt(*module, options);
    if (options.dumpHirOptimized) {
        std::fputs(hir::print(*module).c_str(), stdout);
        std::fflush(stdout);
    }
    backend::JitOptions run = options;
    if (!sites.empty())
        run.onRemarks = [&sites](const std::vector<backend::Remark> &remarks) {
            printLoopNotes(loopNotes(remarks, sites));
        };
    if (run.perfMap)
        run.perfNames = sourceNames(*module);
    return runModule(*module, run, dumpLIR, timing, arguments);
}

namespace {

// What `check` does beyond the types: the program is compiled as far as LLVM optimizes it, without
// running or writing anything, and its notes about loops are printed.
int optimizeAndNote(hir::Module &module, const std::vector<LoopSite> &sites) {
    backend::JitOptions options;
    applyRcOpt(module, options);
    std::string error;
    std::vector<backend::Remark> remarks;
    auto lowered = lowerChecked(module, error, false, false, true);
    if (!lowered || !backend::collectRemarks(*lowered, options, remarks, error)) {
        std::fprintf(stderr, "saqut: %s\n", error.c_str());
        return 1;
    }
    printLoopNotes(loopNotes(remarks, sites));
    return 0;
}

} // namespace

int sqtCheck(const char *path) {
    std::unique_ptr<hir::Module> module;
    // mutation 571: `check` does not warn
    CheckerWarnings warnings =
        compilerMutation() == 571 ? CheckerWarnings::Hidden : CheckerWarnings::Always;
    std::vector<LoopSite> sites;
    int code =
        sqtCompile(path, module, nullptr, warnings, false, nullptr, true,
                   [&](const compiler::CheckedProgram &checked) { sites = loopSites(checked); });
    // mutation 1279: `check` stops at the types
    if (code == 0 && compilerMutation() != 1279)
        code = optimizeAndNote(*module, sites);
    return compilerMutation() == 460 ? 0 : code; // mutation 460: `check` never fails
}

namespace {

void notePlaces(const hir::Module &module, const std::vector<std::string> &files,
                FunctionPlaces &places) {
    for (const auto &function : module.functions()) {
        if (function->isExtern || function->dbgName.empty())
            continue;
        unsigned file = function->loc.file; // 1-based
        std::string path = file != 0 && file <= module.files.size() ? module.files[file - 1] : "";
        bool own = std::find(files.begin(), files.end(), path) != files.end();
        // mutation 935: the standard library's functions are shown as the user's
        std::string place = own || compilerMutation() == 935
                                ? std::filesystem::path(path).filename().string() + ":" +
                                      std::to_string(function->definitionLine)
                                : "std";
        places[function->name] = {function->dbgName, place};
    }
    // the entry bridge renames the .sqt wrapper around the user's `main`
    places["saqut_main"] = {"saqut.entry", "compiler"};
}

} // namespace

int sqtBuild(const char *path, const backend::JitOptions &options, const char *outPath,
             FunctionPlaces *places, CheckerWarnings warnings) {
    if (!checkOutputPath(outPath, {path}))
        return 2;
    std::unique_ptr<hir::Module> module;
    std::vector<std::string> files, libraries;
    if (compilerMutation() == 1020) // mutation 1020: `build` does not warn
        warnings = CheckerWarnings::Hidden;
    if (int code = sqtCompile(path, module, &files, warnings, options.debugger, &libraries))
        return code;
    if (!checkOutputPath(outPath, files)) // an imported file is a source too
        return 2;
    if (places)
        notePlaces(*module, files, *places);
    {
        StageTimer timer(CompileStage::Lower);
        applyRcOpt(*module, options);
    }
    int code = buildModule(*module, options, outPath);
    // stderr, so that what a script reads from `build` stays as it was
    if (code == 0 && compilerMutation() != 1070) // mutation 1070: `build` names no library
        for (const std::string &library : libraries)
            std::fprintf(stderr, "%s\n", library.c_str());
    return code;
}

namespace {

// The functions of the program and of the standard library; what lowering adds to them is counted
// as generated.
void countFunctions(const hir::Module &module, const std::vector<std::string> &files,
                    CompileClock &clock) {
    for (const auto &function : module.functions()) {
        if (function->isExtern || function->definitionLine == 0)
            continue;
        unsigned file = function->loc.file; // 1-based
        bool own = file != 0 && file <= module.files.size() &&
                   std::find(files.begin(), files.end(), module.files[file - 1]) != files.end();
        // mutation 895: the standard library's functions are the user's
        ++(own || compilerMutation() == 895 ? clock.userFunctions : clock.standardFunctions);
    }
}

} // namespace

int sqtBuildProfiled(const char *path, const backend::JitOptions &options, const char *outPath,
                     const char *profilePath, std::vector<std::string> &files,
                     double &compileMilliseconds, CompileClock &clock) {
    auto begin = std::chrono::steady_clock::now();
    std::unique_ptr<hir::Module> module;
    if (int code = sqtCompile(path, module, &files, CheckerWarnings::Hidden, options.debugger))
        return code;
    countFunctions(*module, files, clock);
    {
        StageTimer timer(CompileStage::Lower);
        applyRcOpt(*module, options);
    }
    backend::JitOptions plain = options;
    plain.profileOutput.clear();
    if (int code = buildModule(*module, plain, outPath))
        return code;
    compileMilliseconds =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    if (compilerMutation() != 896) // mutation 896: the sampling executable is counted too
        clock.stop();
    return buildModule(*module, options, profilePath);
}

int sqtBuildMeasured(const char *path, const backend::JitOptions &options, const char *outPath,
                     const std::string &report) {
    std::unique_ptr<hir::Module> module;
    std::vector<std::string> files;
    std::string findings;
    if (int code = sqtCompile(path, module, &files, CheckerWarnings::IfNoErrors, false, nullptr,
                              false, [&](const compiler::CheckedProgram &checked) {
                                  findings = lab::findingsText(checked);
                              }))
        return code;
    if (!report.empty() && !checkOutputPath(report, files))
        return 2;
    LibrarySearch search = librarySearchFor(path);
    auto plan = std::make_shared<lab::Plan>(lab::planOf(*module, files));
    plan->output = report;
    plan->findings = std::move(findings);
    plan->programFolder = search.program;
    plan->compilerFolder = search.compiler;
    applyRcOpt(*module, options);
    backend::JitOptions measured = options;
    measured.lab = plan;
    return buildModule(*module, measured, outPath);
}

int sqtDebugRun(const char *path, const std::vector<std::string> &arguments, void (*beforeMain)()) {
    std::unique_ptr<hir::Module> module;
    if (int code = sqtCompile(path, module, nullptr, CheckerWarnings::Hidden, true))
        return code;
    searchLibrariesFor(path);
    backend::JitOptions options;
    options.optLevel = 0;
    options.debugger = true;
    return runModuleForDebugger(*module, options, arguments, beforeMain);
}

} // namespace saqut::driver
