// The command line `saqut [command] [file] [flags] [-- program arguments]` as data.
#pragma once

#include "backend/Jit.h"

#include <optional>
#include <string>
#include <vector>

namespace saqut::driver {

struct CommandLine {
    std::string command;
    const char *file = nullptr;
    const char *outPath = nullptr;
    std::vector<std::string> programArgs; // what stands after the first `--` (K-140)
    backend::JitOptions options;
    bool dumpLIR = false;
    bool dumpHir = false;
    bool timing = false;
};

// Reads argv; switches of the runtime (--cycles, --preempt) take effect at once. A value is the
// exit code of a call that ends here: help, or a mistake that has been reported.
std::optional<int> parseCommandLine(int argc, char **argv, CommandLine &line);

} // namespace saqut::driver
