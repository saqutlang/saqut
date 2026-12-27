// Tests of the language server's language side (src/language/Analysis.h).
//   saqut-language-tests                      the ctest run
//   saqut-language-tests --fuzz C M Q FILE...   C cuts (0: all) and M token edits per file,
//                                               queries at every Q-th case
#include "Cases.h"
#include "Fuzz.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace saqut::language::testing;

int main(int argc, char **argv) {
    if (argc > 5 && strcmp(argv[1], "--fuzz") == 0) {
        FuzzOptions options{strtoul(argv[2], nullptr, 10), strtoul(argv[3], nullptr, 10),
                            strtoul(argv[4], nullptr, 10)};
        FuzzCounts counts = fuzzFiles({argv + 5, argv + argc}, options);
        printf("files %zu (sampled %zu), cuts %zu, token edits %zu, with queries %zu\n",
               counts.files, counts.sampledFiles, counts.cuts, counts.mutations, counts.queried);
        return 0;
    }
    testDefinitions();
    testHover();
    testCompletions();
    testImports();
    testStatics();
    testWarnings();
    // a small robustness sweep; the wide one is `--fuzz` (also meant for an ASan build)
    fuzzFiles({"std/channel.sqt", "std/sync.sqt", "tests/sqt/thread_23_globals.sqt",
               "tests/sqt/inferred_types.sqt"}, {30, 10, 1});
    printf("language tests: %d checks, %d failed\n", checks(), failures());
    return failures() == 0 ? 0 : 1;
}
