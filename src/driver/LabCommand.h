// `saqut lab <file.sqt> [-o report] [-- arguments]` (DECISIONS.md K-179): the program, measured.
#pragma once

#include "backend/Jit.h"

#include <string>
#include <vector>

namespace saqut::driver {

// Builds the measured program and becomes it: standard streams, signals and the exit code are the
// program's own. Returns only when there is nothing to run.
int labCommand(const char *path, const backend::JitOptions &options, const char *reportPath,
               const std::vector<std::string> &arguments);

} // namespace saqut::driver
