// Driver for .sqt source files: `saqut main.sqt` (compile + JIT + run, SqtDriver.cpp) and the
// end-to-end tests in tests/sqt (SqtTests.cpp) (issue #312).
#pragma once

#include "backend/Jit.h"

#include <string>
#include <vector>

namespace saqut::driver {

// Compiles and runs a .sqt file. The exit code is main's return value; 1 for compile errors,
// 2 for an unreadable file; panics and leaks use the runtime's own codes (101 / 3).
int sqtRun(const char *path, const backend::JitOptions &options, bool dumpLIR, bool timing,
           bool dumpHir = false);

// The program as the debugger runs it: -O0 with debug information and overflow checks.
int sqtDebugRun(const char *path, const std::vector<std::string> &arguments, void (*beforeMain)());

// tests/sqt/*.sqt with directives (`// OUTPUT:`, `// EXIT:`, `// PANIC:`, `// ERROR:`). Returns the
// number of failed checks.
int sqtTests(const backend::JitOptions &options);

} // namespace saqut::driver
