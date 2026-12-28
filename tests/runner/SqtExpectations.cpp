// Reading the directives (driver/SqtExpectations.h).
#include "runner/SqtExpectations.h"

#include "runner/TestRunner.h"

namespace saqut::driver {

namespace {

// Directives that may be written many times: one list entry per line.
bool readListed(const std::string &line, SqtExpectations &expected) {
    struct Listed {
        const char *tag;
        std::vector<std::string> SqtExpectations::*list;
    };
    static const Listed kListed[] = {
        {"// OUTPUT: ", &SqtExpectations::output},
        {"// ERROR: ", &SqtExpectations::errors},
        {"// NO_CALLS: @", &SqtExpectations::noCalls},
        {"// NO_FUNCTION: ", &SqtExpectations::noFunctions},
        {"// NO_LOOP_LOADS: @", &SqtExpectations::noLoopLoads},
        {"// UNCHECKED_LOOP: @", &SqtExpectations::uncheckedLoops},
        {"// NO_RUNTIME_CALL: ", &SqtExpectations::noRuntimeCall},
        {"// RUNTIME_CALL: ", &SqtExpectations::runtimeCall},
        {"// MAY_CYCLE: ", &SqtExpectations::mayCycle},
        {"// STDERR: ", &SqtExpectations::stderrHas},
        {"// PANIC_LINE: ", &SqtExpectations::panicLines},
    };
    std::string value;
    for (const Listed &listed : kListed)
        if (takeDirective(line, listed.tag, value)) {
            (expected.*listed.list).push_back(value);
            return true;
        }
    if (takeDirective(line, "// PANIC_LINE*", value)) {
        size_t colon = value.find(": ");
        for (int i = 0; i < std::stoi(value); ++i)
            expected.panicLines.push_back(value.substr(colon + 2));
        return true;
    }
    return false;
}

// Directives that hold one value; false when the line is none.
bool readSingle(const std::string &line, SqtExpectations &expected) {
    std::string value;
    if (line == "// OUTPUT:")
        expected.output.push_back("");
    else if (takeDirective(line, "// PANIC: ", value))
        expected.panic = value;
    else if (takeDirective(line, "// PANIC_AT: ", value))
        expected.panicAt = value;
    else if (line == "// TEMP_DIR")
        expected.tempDirectory = true;
    else if (takeDirective(line, "// STDOUT: ", value))
        expected.standardOutput = value;
    else if (takeDirective(line, "// CYCLES: ", value))
        expected.cycles = value;
    else if (takeDirective(line, "// POLLS: ", value))
        expected.polls = std::stol(value);
    else if (takeDirective(line, "// MAX_IR_LINES: ", value))
        expected.maxIrLines = std::stol(value);
    else if (takeDirective(line, "// MAX_RSS_MB: ", value))
        expected.maxRssMb = std::stol(value);
    else if (takeDirective(line, "// PREEMPT: ", value))
        expected.preemptOff = value == "off";
    else if (line == "// PARALLEL")
        expected.parallel = true;
    else if (line == "// NO_LEAK")
        expected.noLeak = true;
    else if (line == "// ANY_ORDER")
        expected.anyOrder = true;
    else if (line == "// KERNEL_ORDER")
        expected.kernelOrder = true;
    else if (takeDirective(line, "// DEBUG: ", value))
        expected.debug = value == "on";
    else if (takeDirective(line, "// EXIT: ", value)) {
        expected.exitCode = std::stoi(value);
        expected.exitGiven = true;
    } else
        return false;
    return true;
}

// Every name above, and `LEAK_EXPECTED`, which tests/aot_compare.py and tests/net.py read.
const std::vector<std::string> kNames = {
    "OUTPUT",       "ERROR",           "NO_CALLS",     "NO_FUNCTION", "NO_LOOP_LOADS",
    "UNCHECKED_LOOP", "NO_RUNTIME_CALL", "RUNTIME_CALL", "MAY_CYCLE",   "STDERR",
    "PANIC_LINE",   "PANIC",           "PANIC_AT",     "TEMP_DIR",    "STDOUT",
    "CYCLES",       "POLLS",           "MAX_IR_LINES", "MAX_RSS_MB",  "PREEMPT",
    "PARALLEL",     "NO_LEAK",         "ANY_ORDER",    "KERNEL_ORDER", "DEBUG",
    "EXIT",         "LEAK_EXPECTED"};

bool isUnknown(const std::string &line) {
    return line.rfind("// LEAK_EXPECTED", 0) != 0 && looksLikeDirective(line, "//", kNames);
}

} // namespace

SqtExpectations readSqtExpectations(const std::string &text) {
    SqtExpectations expected;
    int number = 0;
    for (const std::string &line : splitLines(text)) {
        ++number;
        if (!readListed(line, expected) && !readSingle(line, expected) && isUnknown(line))
            expected.unknown.push_back("line " + std::to_string(number) + ": " + line);
    }
    return expected;
}

} // namespace saqut::driver
