// Driver for .sqt source files: run (compile + JIT), check and build (issue #312).
#pragma once

#include "backend/Jit.h"

#include <string>
#include <vector>

namespace saqut::driver {

// Compiles and runs a .sqt file. The exit code is main's return value; 1 for compile errors,
// 2 for an unreadable file; panics and leaks use the runtime's own codes (101 / 3).
int sqtRun(const char *path, const backend::JitOptions &options, bool dumpLIR, bool timing,
           bool dumpHir = false, const std::vector<std::string> &arguments = {});

// Every diagnostic of the program and its imports, nothing is run or written: 0, 1 (errors) or 2
// (the file cannot be read).
int sqtCheck(const char *path);

// An executable at `outPath` that behaves like `run`. Exit codes as sqtCheck, 2 also for an output
// that cannot be written; on any failure `outPath` is left as it was.
int sqtBuild(const char *path, const backend::JitOptions &options, const char *outPath);

// The program as the debugger runs it: -O0 with debug information and overflow checks.
int sqtDebugRun(const char *path, const std::vector<std::string> &arguments, void (*beforeMain)());

} // namespace saqut::driver
