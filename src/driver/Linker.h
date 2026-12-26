// The link step of `saqut build`, `saqut bench` and `saqut lab`: the object file and the runtime library become
// an executable.
#pragma once

#include <string>

namespace saqut::driver {

// The runtime an executable is linked with.
enum class RuntimeKind {
    Plain,   // `build`
    Profile, // `bench --profile`: samples itself
    Lab,     // `saqut lab`: records its call tree
};

// Reports a file of the installation that is missing; called before any work is done.
bool checkLinkerFiles(RuntimeKind kind = RuntimeKind::Plain);

// Writes the executable `out`; reports what failed.
bool linkExecutable(const std::string &object, const std::string &out,
                    RuntimeKind kind = RuntimeKind::Plain);

} // namespace saqut::driver
