// `saqut build --trace`: the build, and where its time went.
#pragma once

#include "backend/Jit.h"

namespace saqut::driver {

// Builds as `build` does (same exit codes, same executable); the trace goes to stdout when the
// executable has been written.
int traceBuild(const char *path, const backend::JitOptions &options, const char *outPath);

} // namespace saqut::driver
