// saqut-tests: the test suites of the compiler (not part of the `saqut` binary).
//   saqut-tests [all|sqt|hir|http] [options]     default: all
//   saqut-tests sqt/2/4                          the second of four parts of `sqt`
//   saqut-tests sqt|hir|neg-hir|rcopt <name>     only the programs whose file name has <name>
//                                                (sqt also reads SAQUT_SQT_ONLY)
// options: -O0..-O3  --debug  --no-rc-opt  --dump-lir  --dump-llvm  --alloc=malloc
#include "runner/Tests.h"

#include "runtime/heap.h"

#include <cstdio>
#include <cstring>

using namespace saqut;

namespace {

bool takeOption(const char *argument, backend::JitOptions &options, bool &dumpLIR) {
    if (!std::strncmp(argument, "-O", 2) && argument[2] >= '0' && argument[2] <= '3')
        options.optLevel = argument[2] - '0';
    else if (!std::strcmp(argument, "--debug") || !std::strcmp(argument, "-g"))
        options.debugger = true;
    else if (!std::strcmp(argument, "--no-rc-opt"))
        options.rcOpt = false;
    else if (!std::strcmp(argument, "--dump-lir"))
        dumpLIR = true;
    else if (!std::strcmp(argument, "--dump-llvm"))
        options.dumpLLVM = true;
    else if (!std::strcmp(argument, "--alloc=malloc"))
        rt::heapSetMallocMode(true); // one malloc per block
    else
        return false;
    return true;
}

// A failed check is 1; a name no program has is 2 (the suites return -1 for it).
int exitCode(int failures) { return failures < 0 ? 2 : failures ? 1 : 0; }

} // namespace

namespace saqut::driver { int heapTests(); }
int main(int argc, char **argv) {
    backend::JitOptions options;
    bool dumpLIR = false;
    const char *suite = "all";
    const char *only = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (i == 1 && argv[i][0] != '-')
            suite = argv[i];
        else if (argv[i][0] != '-' && only == nullptr)
            only = argv[i];
        else if (!takeOption(argv[i], options, dumpLIR)) {
            std::fprintf(stderr, "saqut-tests: unknown option %s\n", argv[i]);
            return 2;
        }
    }
    bool takesName = !std::strncmp(suite, "sqt", 3) || !std::strcmp(suite, "hir") ||
                     !std::strcmp(suite, "neg-hir") || !std::strcmp(suite, "rcopt");
    if (only != nullptr && !takesName) {
        std::fprintf(stderr, "saqut-tests: suite '%s' takes no name (got '%s')\n", suite, only);
        return 2;
    }
    if (!std::strcmp(suite, "all"))
        return driver::runAllTests(options, dumpLIR);
    if (!std::strcmp(suite, "sqt"))
        return exitCode(driver::sqtTests(options, 0, 1, only));
    unsigned part = 0, parts = 0;
    if (std::sscanf(suite, "sqt/%u/%u", &part, &parts) == 2 && part >= 1 && part <= parts)
        return exitCode(driver::sqtTests(options, part - 1, parts, only));
    if (!std::strcmp(suite, "hir"))
        return exitCode(driver::hirTests(options, only));
    if (!std::strcmp(suite, "neg-hir") || !std::strcmp(suite, "rcopt"))
        return exitCode(driver::hirTests(options, only, suite));
    if (!std::strcmp(suite, "heap"))
        return driver::heapTests() ? 1 : 0;
    if (!std::strcmp(suite, "http"))
        return driver::httpParserTests() ? 1 : 0;
    std::fprintf(stderr, "saqut-tests: unknown suite '%s' (all/sqt/hir/neg-hir/rcopt/heap/http)\n", suite);
    return 2;
}
