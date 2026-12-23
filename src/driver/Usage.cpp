// Help texts (driver/Usage.h).
#include "driver/Usage.h"

#include <cstdio>

namespace saqut::driver {

void printUsage() {
    std::puts(
        "saqut v2 (HeavyIR + LightIR backend)\n\n"
        "  saqut run   <file.hir|.lir> [options]      parse, JIT, run @main\n"
        "  saqut <file.sqt>                           compile and run a source file (--dump-hir / "
        "--dump-hir-opt print the HeavyIR before / after rc-opt)\n"
        "  saqut fmt   <file.hir|.lir>                parse and print in canonical form\n"
        "  saqut lower <file.hir>                     print the lowered LightIR\n"
        "  saqut build <file.hir> [-o output] [-g]    AOT: executable (-g: DWARF)\n\n"
        "options: -O0..-O3  --dump-lir  --dump-llvm  --debug (gdb, .lir lines)  --time\n"
        "         --cycles=auto|manual|off (cycle collector; default auto)\n"
        "         --no-rc-opt (turn off the HeavyIR rc-opt pass; it only runs at -O1+ anyway)");
}

} // namespace saqut::driver
