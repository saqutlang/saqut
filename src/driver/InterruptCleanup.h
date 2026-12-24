// The temporary directories of `build` and `bench` when the command is interrupted: a signal that
// ends the process runs no destructor, so they are removed by a handler (driver/OutputFile.h,
// driver/BenchCommand.cpp).
#pragma once

#include <string>

namespace saqut::driver {

// Makes a directory (`mkdtemp`: `pattern` ends with XXXXXX and becomes its path); false with errno
// set when that fails. Until `keepOnInterrupt`: SIGINT, SIGTERM or SIGHUP removes `directory` and the files in it, then
// ends the process as it would have. A signal that is ignored stays ignored. Directories are
// removed newest first, so one may lie inside an older one; they hold no other directories.
bool makeInterruptSafeDirectory(std::string &pattern);
// Takes back the newest `makeInterruptSafeDirectory`.
void keepOnInterrupt();

} // namespace saqut::driver
