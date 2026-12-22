// Debug contract tests: DWARF verification, .saqut_debug, lldb (AOT + JIT). lldb is required.
#pragma once

#include "backend/Jit.h"

namespace saqut::driver {

// Returns the number of failed tests.
int debugTests(const backend::JitOptions &opts);

} // namespace saqut::driver
