// The suites of `saqut-tests` that have no header of their own.
#pragma once

#include "backend/Jit.h"

namespace saqut::driver {

// Each returns the number of failed checks.
int lirFileTests();                               // examples/*.lir, tests/neg/*.lir
// `only`: the programs whose file name has it; `directory`: that one of the three.
// -1 when `only` matches no program, in sqtTests too.
int hirTests(const backend::JitOptions &options, const char *only = nullptr,
             const char *directory = nullptr);
// tests/sqt; every `parts`th program from number `part` (0 ..< parts) on
int sqtTests(const backend::JitOptions &options, size_t part = 0, size_t parts = 1,
             const char *only = nullptr); // null: SAQUT_SQT_ONLY
int httpParserTests();                            // runtime/http_request_parser.h

// Every suite and the built-in LightIR programs; the exit code of `saqut-tests all`.
int runAllTests(const backend::JitOptions &options, bool dumpLIR);
// The pipe primitives of the watcher tests (runner/WatcherProbes.cpp).
void registerWatcherProbes();
void registerNetProbes();

} // namespace saqut::driver
