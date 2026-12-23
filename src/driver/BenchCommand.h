// `saqut bench`: how long a program takes. It is built once as an executable, which is then run
// several times; the compilation is not measured.
#pragma once

#include "backend/Jit.h"

#include <string>
#include <vector>

namespace saqut::driver {

// The runs read an empty stdin and what they print is not shown. 0 and the times; the exit code of
// sqtBuild; or, when a run ends with an error, that run's exit code and what it wrote to stderr.
int benchCommand(const char *path, const backend::JitOptions &options,
                 const std::vector<std::string> &arguments);

} // namespace saqut::driver
