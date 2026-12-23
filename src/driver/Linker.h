// The link step of `saqut build` and `saqut bench`: the object file and the runtime library become
// an executable.
#pragma once

#include <string>

namespace saqut::driver {

// Reports a file of the installation that is missing; called before any work is done.
bool checkLinkerFiles();

// Writes the executable `out`; reports what failed.
bool linkExecutable(const std::string &object, const std::string &out);

} // namespace saqut::driver
