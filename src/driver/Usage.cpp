// Help texts (driver/Usage.h).
#include "driver/Usage.h"

#include <cstdio>

namespace saqut::driver {

void printUsage() {
    std::puts(
        "saqut " SAQUT_VERSION "\n"
        "usage: saqut [command] [file] [flags] [-- program arguments]\n\n"
        "  run <file.sqt>                 compile and run (also: saqut <file.sqt>)\n"
        "  build <file.sqt> -o <output>   compile to an executable\n"
        "  check <file.sqt>               report errors and warnings, run nothing; slow loops too\n"
        "  lint <file.sqt|folder>         report how the code looks, change nothing\n"
        "  ir <file.sqt>                  show the generated code (LLVM IR)\n"
        "  lab <file.sqt>                 run once, every function call measured\n"
        "  bench <file.sqt>               run the program several times and report the times\n"
        "  fmt <file.sqt|folder>          format the source files in place\n"
        "  exec \"<text>\"                  run statements; prints the last value\n"
        "  docs [topic|name]              read the documentation\n"
        "  lsp                            language server for editors (stdin/stdout)\n"
        "  dap                            debug adapter for editors (stdin/stdout)\n"
        "  help                           this text\n\n"
        "flags:\n"
        "  -o <output>   name of the executable (build); file of the report (lab)\n"
        "  --live <file> write the numbers to <file> as JSON four times a second (lab)\n"
        "  -O0..-O3      optimization level (default -O3)\n"
        "  --cpu <name>  processor to generate code for (build, ir): v1 v2 v3 v4 native\n"
        "                skylake znver3. build: v1 (every x86-64) if not given; a program\n"
        "                built for more stops at start on a processor without it\n"
        "  --fn <name>   only this function (ir)\n"
        "  --asm         assembly instead of LLVM IR (ir)\n"
        "  --why         what LLVM optimized and what it could not, by source line (ir)\n"
        "  --perf        function names for Linux perf (run):\n"
        "                  perf record saqut run app.sqt --perf\n"
        "  --trace       where the compile time went (build)\n"
        "  --check       only list the files `fmt` would change\n"
        "  --profile     also report where the time goes (bench)\n"
        "  --runs <n>    how many times the program runs, 1 to 100000 (bench)\n"
        "  --debug       debug information and runtime checks\n"
        "  --            what follows goes to the program (run, bench, exec)\n"
        "  --help        this text\n"
        "  --version     the version");
}

void printDeveloperUsage() {
    std::puts("for developing the compiler\n\n"
              "  run <file.hir|.lir>            parse, JIT, run @main\n"
              "  fmt <file.hir|.lir>            parse and print in canonical form\n"
              "  lower <file.hir>               print the lowered LightIR\n"
              "  build <file.hir> -o <output>   executable from HeavyIR (-g: DWARF)\n\n"
              "  --dump-hir --dump-hir-opt      HeavyIR before / after rc-opt\n"
              "  --dump-lir --dump-llvm         LightIR, optimized LLVM IR\n"
              "  --dump-cycles                  which types may form cycles\n"
              "  --cycles=auto|manual|off       cycle collector (default auto)\n"
              "  --no-rc-opt                    turn off the HeavyIR rc-opt pass\n"
              "  --preempt=on|off               safepoints for preemption (default on)\n"
              "  --time                         compile and run times\n"
              "  -g                             the same as --debug");
}

} // namespace saqut::driver
