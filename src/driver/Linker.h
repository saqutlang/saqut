// The link step of `saqut build` and `saqut bench`: the object file and the runtime library become
// an executable.
#pragma once

#include <string>

namespace saqut::driver {

// Reports a file of the installation that is missing; called before any work is done.
bool checkLinkerFiles(bool profile = false);

// Writes the executable `out`; reports what failed. `profile`: the program of `bench --profile`,
// linked with the sampling runtime.
bool linkExecutable(const std::string &object, const std::string &out, bool profile = false);

} // namespace saqut::driver
