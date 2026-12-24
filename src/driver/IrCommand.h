// `saqut ir`: the code generated for a program, as LLVM IR or assembly. Nothing is run.
#pragma once

#include "backend/Jit.h"

namespace saqut::driver {

// Without `function` the functions of the given file; with it, every function of that name (all
// overloads and generic copies). `why`: not the code but what LLVM
// reported while optimizing it (driver/WhyReport.h). 0, 1 (compile errors, no such function) or 2 (unreadable file).
int irCommand(const char *path, const backend::JitOptions &options, const char *function,
              bool assembly, bool why);

} // namespace saqut::driver
