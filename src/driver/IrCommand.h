// `saqut ir`: the code generated for a program, as LLVM IR or assembly. Nothing is run.
#pragma once

#include "backend/Jit.h"

namespace saqut::driver {

// Without `function` the functions of the given file; with it, every function of that name (all
// overloads and generic copies). 0, 1 (compile errors, no such function) or 2 (unreadable file).
int irCommand(const char *path, const backend::JitOptions &options, const char *function,
              bool assembly);

} // namespace saqut::driver
