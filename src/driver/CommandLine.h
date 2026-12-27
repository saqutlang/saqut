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
    const char *livePath = nullptr;       // `lab --live`
    const char *runs = nullptr;           // `bench --runs`
    const char *function = nullptr;       // `ir --fn`
    const char *cpu = nullptr;            // `build --cpu`, `ir --cpu`
    bool assembly = false;                // `ir --asm`
    std::vector<std::string> programArgs; // what stands after the first `--` (K-140)
    const char *runtimeFlag = nullptr;    // a switch that only reaches a program run here
    const char *flag = nullptr;           // the first flag: `docs` takes none
    backend::JitOptions options;
    bool dumpLIR = false;
    bool dumpHir = false;
    bool timing = false;
    bool profile = false;   // `bench --profile`
    bool why = false;       // `ir --why`
    bool trace = false;     // `build --trace`
    bool checkOnly = false; // `fmt --check`
};

// Reads argv; switches of the runtime (--cycles, --preempt) take effect at once. A value is the
// exit code of a call that ends here: help, the version, or a mistake that has been reported.
std::optional<int> parseCommandLine(int argc, char **argv, CommandLine &line);

} // namespace saqut::driver
