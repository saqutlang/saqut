// The help texts of the command line.
#pragma once

namespace saqut::driver {

// The shape of every call, for the mistakes that name it.
inline constexpr const char *kUsageLine =
    "usage: saqut [command] [file] [flags] [-- program arguments]; see `saqut help`";

// What a user of the language needs.
void printUsage();
// What only helps to develop the compiler (`saqut help dev`).
void printDeveloperUsage();

} // namespace saqut::driver
