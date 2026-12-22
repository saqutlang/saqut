// Driver for .hir files: run, format, lower, test.
#pragma once

#include "backend/Jit.h"
#include "heavyir/HIR.h"
#include "heavyir/RcOpt.h"

#include <string>
#include <vector>

namespace saqut::driver {

// HeavyIR -> LightIR -> LLVM -> run. Returns 3 if live allocations remain after @main.
int hirRun(const char *path, const backend::JitOptions &opts, bool dumpLIR, bool timing);
int hirFmt(const char *path);
// AOT: produce an executable (opts.debugger = -g: DWARF + .saqut_debug)
int hirBuild(const char *path, const backend::JitOptions &opts, const char *outPath);
int hirLower(const char *path);

// Apply the rc-opt pass in place on the module (if opts.optLevel >= 1 && opts.rcOpt). It modifies the module:
// use a separate (fresh) module for -O0 / disabled runs.
hir::RcOptStats applyRcOpt(hir::Module &m, const backend::JitOptions &opts);

// For frontends: run / AOT-compile a ready (verified) HeavyIR module.
int runModule(const hir::Module &m, const backend::JitOptions &opts, bool dumpLIR, bool timing,
              const std::vector<std::string> &args);
int buildModule(const hir::Module &m, const backend::JitOptions &opts, const std::string &outPath); // print the lowered LightIR

// For the debugger's child process (src/debugger/Debuggee.cpp): like runModule, but without the
// runtime debug checks of `--debug` (their report would change what the program prints) and with
// `beforeMain` (may be null) called on the program's first thread before `main`.
int runModuleForDebugger(const hir::Module &m, const backend::JitOptions &opts,
                         const std::vector<std::string> &args, void (*beforeMain)());

// tests/hir/*.hir (output/panic/leak), tests/neg-hir/*.hir (verifier), round-trip tests.
// Returns the number of failed tests.
int hirTests(const backend::JitOptions &opts);

} // namespace saqut::driver
