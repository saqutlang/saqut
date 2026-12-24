// The temporary directories of `build` and `bench` when the command is interrupted: a signal that
// ends the process runs no destructor, so they are removed by a handler (driver/OutputFile.h,
// driver/BenchCommand.cpp).
#pragma once

#include <string>

namespace saqut::driver {

// Until `keepOnInterrupt`: SIGINT, SIGTERM or SIGHUP removes `directory` and the files in it, then
// ends the process as it would have. A signal that is ignored stays ignored. Directories are
// removed newest first, so one may lie inside an older one; they hold no other directories.
void removeOnInterrupt(const std::string &directory);
// Takes back the newest `removeOnInterrupt`.
void keepOnInterrupt();

} // namespace saqut::driver
