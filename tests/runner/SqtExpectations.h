// The `// OUTPUT:`-style directives of a tests/sqt program.
#pragma once

#include <string>
#include <vector>

namespace saqut::driver {

struct SqtExpectations {
    std::vector<std::string> output;
    std::vector<std::string> errors;
    std::string panic;
    std::string panicAt; // `// PANIC_AT: file.sqt:line:col`: where the panic is reported
    int exitCode = 0;
    bool exitGiven = false;
    // `// NO_CALLS: @sqt.main`: the optimized LLVM IR of that function calls no `sqt.*` function
    // (generated helpers such as the `as` conversions are inlined; runtime calls are allowed).
    std::vector<std::string> noCalls;
    // `// NO_LOOP_LOADS: @sqt.fill`: in the optimized LLVM IR of that function no loop contains a
    // `load ptr` or `load i64` (the array header fields: data pointer, length), so the data pointer
    // of an array is loaded once, outside the write loop. Use int/uint element types in such tests.
    std::vector<std::string> noLoopLoads;
    std::vector<std::string> uncheckedLoops; // functions with a loop copy without checks
    // `// NO_FUNCTION: .trim(`: the optimized LLVM IR defines no function whose header contains
    // this text (a std function nothing calls is not compiled).
    std::vector<std::string> noFunctions;
    // `// MAX_IR_LINES: n`: the optimized LLVM IR of the whole program has at most n lines: code
    // growth is bounded (not under ASan or TSan, whose instrumentation is part of the IR).
    long maxIrLines = 0;
    // `// CYCLES: auto|manual|off`: the cycle collector mode (docs/ADR.md ADR-1); default auto.
    std::string cycles;
    // `// TEMP_DIR`: the program runs in its own empty directory with a few things prepared that
    // saQut cannot make (links, a FIFO, files without permission); TempDirectory.h.
    bool tempDirectory = false;
    // `// STDOUT: /dev/full` or `closed-pipe` (a pipe without a reader): standard output of the run
    std::string standardOutput;
    long polls = -1;   // `// POLLS: n`: safepoints run in counting mode; the program must take
                       // exactly n slow paths
    long maxRssMb = 0; // `// MAX_RSS_MB: n`: peak resident set of the run (not under ASan, which
                       // has its own leak check, or TSan, whose shadow memory counts)
    bool preemptOff =
        false; // `// PREEMPT: off`: no safepoints (tests of the optimizer's alias classes)
    // `// MAY_CYCLE: Name yes|no`: the cycle analysis verdict for a concrete heap type
    // (`--dump-cycles`).
    std::vector<std::string> mayCycle;
    // `// NO_RUNTIME_CALL: rt_name` / `// RUNTIME_CALL: rt_name`: the optimized LLVM IR of the
    // whole program has (or has no) `call` of that runtime function.
    std::vector<std::string> noRuntimeCall, runtimeCall;
    // `// STDERR: text`: stderr contains the text. `// DEBUG: on`: run with runtime debug checking.
    std::vector<std::string> stderrHas;
    bool debug = false;
    // `// PANIC_LINE: text` / `// PANIC_LINE*n: text`: the lines of stderr that contain `panic: `
    // are exactly these (in any order), each written n times. Such a program also runs with debug
    // checking: the line of a thread panic does not depend on the mode (K-128).
    std::vector<std::string> panicLines;
    // `// ANY_ORDER`: the language does not fix the order of the lines; with several workers they
    // are compared sorted (with one worker always exactly).
    bool anyOrder = false;
    // `// KERNEL_ORDER`: like ANY_ORDER, with one worker too: the kernel decides which of the
    // waiting threads is woken first (sockets).
    bool kernelOrder = false;
    // `// NO_LEAK`: the leak counter must be zero although threads died of a panic (in the other
    // programs it is not checked then: a dead thread may leak what only its frames held, K-127).
    bool noLeak = false;
    // `// PARALLEL`: the program can only finish with several workers, so it runs with 4 only.
    bool parallel = false;
    // Comment lines that look like a directive but are none, `line N: text`: the test fails.
    std::vector<std::string> unknown;
};

SqtExpectations readSqtExpectations(const std::string &text);

} // namespace saqut::driver
