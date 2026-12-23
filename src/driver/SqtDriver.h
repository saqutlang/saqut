// Driver for .sqt source files: `saqut main.sqt` (compile + JIT + run) (issue #312).
#pragma once

#include "backend/Jit.h"

#include <string>
#include <vector>

namespace saqut::driver {

// Compiles and runs a .sqt file. The exit code is main's return value; 1 for compile errors,
// 2 for an unreadable file; panics and leaks use the runtime's own codes (101 / 3).
int sqtRun(const char *path, const backend::JitOptions &options, bool dumpLIR, bool timing,
           bool dumpHir = false, const std::vector<std::string> &arguments = {});

// The program as the debugger runs it: -O0 with debug information and overflow checks.
int sqtDebugRun(const char *path, const std::vector<std::string> &arguments, void (*beforeMain)());

} // namespace saqut::driver
