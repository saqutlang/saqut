// Command dispatch (driver/Commands.h).
#include "driver/Commands.h"

#include "driver/HirDriver.h"
#include "driver/LirDriver.h"
#include "driver/SqtDriver.h"
#include "driver/Usage.h"
#include "runtime/Experiment.h"

#include <cstdio>
#include <string_view>

namespace saqut::driver {

int runCommand(const CommandLine &line) {
    std::string command = line.command;
    const char *file = line.file;
    // `saqut main.sqt` is shorthand for `saqut run main.sqt`
    if (!file && command.size() > 4 && command.ends_with(".sqt")) {
        file = line.command.c_str();
        command = "run";
    }
#ifdef SAQUT_EXPERIMENT
    if (command == "fastalloctest")
        return experiment::fastAllocatorSelfTest() ? 1 : 0;
#endif
    if (command.empty()) {
        printUsage();
        return 2;
    }
    if ((command == "run" || command == "fmt" || command == "lower" || command == "build") &&
        !file) {
        std::fprintf(stderr, "saqut: %s needs a .hir/.lir file\n", command.c_str());
        return 2;
    }
    std::string_view name = file ? file : "";
    if (command == "run" && name.size() > 4 && name.ends_with(".sqt"))
        return sqtRun(file, line.options, line.dumpLIR, line.timing, line.dumpHir,
                      line.programArgs);
    bool hir = name.size() > 4 && name.ends_with(".hir");
    if (command == "run")
        return hir ? hirRun(file, line.options, line.dumpLIR, line.timing)
                   : lirRun(file, line.options, line.dumpLIR, line.timing);
    if (command == "fmt")
        return hir ? hirFmt(file) : lirFmt(file);
    if (command == "lower" && hir)
        return hirLower(file);
    if (command == "build" && hir)
        return hirBuild(file, line.options, line.outPath);
    std::fprintf(stderr, "saqut: unknown command '%s' (run/fmt/lower/build/lsp/dap)\n",
                 command.c_str());
    return 2;
}

} // namespace saqut::driver
