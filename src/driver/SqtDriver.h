// Driver for .sqt source files: run (compile + JIT), check and build (issue #312).
#pragma once

#include "backend/Jit.h"
#include "compiler/Compiler.h"
#include "heavyir/HIR.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace saqut {
class CompileClock;
}

namespace saqut::driver {

// Each diagnostic on stderr, against the file its span points into. `errorsOnly` leaves the
// warnings out: `run` and `exec` show only what stops the program (DECISIONS.md K-195).
void printDiagnostics(const frontend::DiagnosticSink &sink, const compiler::SourceSet &sources,
                      bool errorsOnly = false);

// Which warnings of the type checker a compilation shows (DECISIONS.md K-165).
enum class CheckerWarnings {
    Hidden,     // `ir`, `bench` and the debugger
    ErrorsOnly, // `run`: no warning at all, not even one of the parser (K-195)
    IfNoErrors, // `build`: before the executable is written
    Always,     // `check`
};

// Loads, checks and emits the HeavyIR; every diagnostic is printed. 0 and a module, or the exit
// code of a program that never runs (1: errors, 2: unreadable). `files` receives the paths of the
// program's own files. `forDebugger`: the module is built for --debug. `inspect` is given the
// checked program when it has no errors.
int sqtCompile(const char *path, std::unique_ptr<hir::Module> &module,
               std::vector<std::string> *files = nullptr,
               CheckerWarnings warnings = CheckerWarnings::Hidden, bool forDebugger = false,
               std::vector<std::string> *libraries = nullptr, bool checkOnly = false,
               const std::function<void(const compiler::CheckedProgram &)> &inspect = {});

// Compiles and runs a .sqt file. The exit code is main's return value; 1 for compile errors,
// 2 for an unreadable file; panics and leaks use the runtime's own codes (101 / 3).
int sqtRun(const char *path, const backend::JitOptions &options, bool dumpLIR, bool timing,
           bool dumpHir = false, const std::vector<std::string> &arguments = {});

// Every diagnostic of the program and its imports, nothing is run or written: 0, 1 (errors) or 2
// (the file cannot be read).
int sqtCheck(const char *path);

// An executable at `outPath` that behaves like `run`. Exit codes as sqtCheck, 2 also for an output
// that cannot be written; on any failure `outPath` is left as it was.
// `places` (`build --trace`) receives, by symbol, what each function of the program is called and
// where it is written.
struct FunctionPlace {
    std::string name, place; // "file:line" or "std"
};
using FunctionPlaces = std::map<std::string, FunctionPlace>;
int sqtBuild(const char *path, const backend::JitOptions &options, const char *outPath,
             FunctionPlaces *places = nullptr,
             CheckerWarnings warnings = CheckerWarnings::IfNoErrors);

// `bench --profile`: the executable at `outPath` and, from the same compilation, the one that
// samples itself into options.profileOutput at `profilePath`. `files` receives the program's own
// source files, `compileMilliseconds` the time the first executable took and `clock`, which is
// stopped after it, where that time went.
int sqtBuildProfiled(const char *path, const backend::JitOptions &options, const char *outPath,
                     const char *profilePath, std::vector<std::string> &files,
                     double &compileMilliseconds, CompileClock &clock);

// `saqut lab`: the measured executable at `outPath`, with the plan of what it measures. `report`
// is the report file (empty: stderr) and must not be a source of the program.
int sqtBuildMeasured(const char *path, const backend::JitOptions &options, const char *outPath,
                     const std::string &report);

// The program as the debugger runs it: -O0 with debug information and overflow checks.
int sqtDebugRun(const char *path, const std::vector<std::string> &arguments, void (*beforeMain)());

} // namespace saqut::driver
