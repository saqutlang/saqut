// `saqut exec "text"`: a few statements run without a file.
#pragma once

#include "backend/Jit.h"

#include <string>
#include <vector>

namespace saqut::driver {

// Compiles the program the text stands for (driver/ExecProgram.h) and runs it. Diagnostics and
// panics name places in the text as `<exec>:line:column`.
int execCommand(const std::string &text, const backend::JitOptions &options, bool dumpLIR,
                bool timing, const std::vector<std::string> &arguments);

} // namespace saqut::driver
