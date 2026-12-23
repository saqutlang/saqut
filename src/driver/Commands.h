// Runs the command a parsed command line names.
#pragma once

#include "driver/CommandLine.h"

namespace saqut::driver {

// The exit code of the process.
int runCommand(const CommandLine &line);

} // namespace saqut::driver
