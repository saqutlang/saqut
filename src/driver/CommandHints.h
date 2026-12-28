// What to say to a command line that names no usable file or command (driver/CommandHints.cpp).
#pragma once

namespace saqut::driver {

// `run` and `fmt` take `.sqt` (and the developers' `.hir`, `.lir`): says why `path` is none of
// them, or cannot be opened. The exit code.
int reportUnusableFile(const char *path);

} // namespace saqut::driver
