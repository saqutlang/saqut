// Driver for .lir files (the backend's own input form): run and format.
#pragma once

#include "backend/Jit.h"

namespace saqut::driver {

// Parses, verifies and JITs the file, then calls @main; an integer result is the exit code.
int lirRun(const char *path, const backend::JitOptions &options, bool dumpLIR, bool timing);
// Prints the file in canonical form.
int lirFmt(const char *path);

} // namespace saqut::driver
