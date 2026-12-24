// Searching the textual LLVM IR (driver/SqtIrChecks.h).
#include "runner/SqtIrChecks.h"

#include <map>
#include <set>

namespace saqut::driver {

namespace {

// The `call` lines of one function in the textual LLVM IR; empty and `found = false` when there is
// no such function.
std::vector<std::string> callLines(const std::string &ir, const std::string &function,
                                   bool &found) {
    std::vector<std::string> calls;
    std::string header = "@" + function + "(";
    size_t at = 0;
    found = false;
    while ((at = ir.find("define ", at)) != std::string::npos) {
        size_t lineEnd = ir.find('\n', at);
        size_t bodyEnd = ir.find("\n}", lineEnd);
        if (bodyEnd == std::string::npos)
            bodyEnd = ir.size();
        if (ir.substr(at, lineEnd - at).find(header) != std::string::npos) {
            found = true;
            for (const std::string &line : splitLines(ir.substr(lineEnd, bodyEnd - lineEnd)))
                if (line.find(" call ") != std::string::npos &&
                    line.find(" @sqt.") != std::string::npos)
                    calls.push_back(line);
            return calls;
        }
        at = bodyEnd;
    }
    return calls;
}

// The lines of one function; false when there is no such function.
bool functionLines(const std::string &ir, const std::string &function,
                   std::vector<std::string> &lines) {
    std::string header = "@" + function + "(";
    size_t at = ir.find("define ");
    while (at != std::string::npos) {
        size_t lineEnd = ir.find('\n', at);
        if (ir.substr(at, lineEnd - at).find(header) != std::string::npos)
            break;
        at = ir.find("define ", lineEnd);
    }
    if (at == std::string::npos)
        return false;
    size_t bodyEnd = ir.find("\n}", at);
    lines = splitLines(ir.substr(at, bodyEnd - at));
    return true;
}

// The loops (label line .. back-edge line). A loop is the text between a block label and a later
// branch back to it (LLVM keeps the layout of a loop contiguous), which is enough for the loops of
// the generated code.
std::vector<std::pair<size_t, size_t>> loopsOf(const std::vector<std::string> &lines) {
    std::map<std::string, size_t> labels;
    for (size_t i = 0; i < lines.size(); ++i)
        if (!lines[i].empty() && lines[i][0] != ' ' && lines[i].find(':') != std::string::npos)
            labels[lines[i].substr(0, lines[i].find(':'))] = i;
    std::vector<std::pair<size_t, size_t>> loops;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (lines[i].find(" br ") == std::string::npos)
            continue;
        for (size_t at = lines[i].find("label %"); at != std::string::npos;
             at = lines[i].find("label %", at + 1)) {
            size_t end = lines[i].find_first_of(",", at);
            auto target = labels.find(lines[i].substr(
                at + 7, end == std::string::npos ? std::string::npos : end - at - 7));
            if (target != labels.end() && target->second <= i)
                loops.push_back({target->second, i});
        }
    }
    return loops;
}

// The `load ptr` / `load i64` lines that lie inside an innermost loop of one function. Only the
// innermost ones count: the outer loop of a split loop (K-115) may load a header once per chunk,
// the element loop inside it may not.
std::vector<std::string> loopLoadLines(const std::string &ir, const std::string &function,
                                       bool &found) {
    std::vector<std::string> loads, lines;
    found = functionLines(ir, function, lines);
    if (!found)
        return loads;
    std::vector<std::pair<size_t, size_t>> loops = loopsOf(lines);
    std::set<size_t> inLoop;
    for (const auto &outer : loops) {
        bool innermost = true;
        for (const auto &inner : loops)
            if (inner != outer && inner.first >= outer.first && inner.second <= outer.second)
                innermost = false;
        if (innermost)
            for (size_t k = outer.first; k <= outer.second; ++k)
                inLoop.insert(k);
    }
    for (size_t i : inLoop)
        if (lines[i].find(" = load ptr,") != std::string::npos ||
            lines[i].find(" = load i64,") != std::string::npos)
            loads.push_back(lines[i]);
    return loads;
}

void checkRuntimeCalls(const SqtExpectations &expected, const std::string &name,
                       const std::string &ir, TestReport &report) {
    auto called = [&](const std::string &symbol) {
        for (const std::string &line : splitLines(ir))
            if (line.find("call ") != std::string::npos &&
                line.find("@" + symbol + "(") != std::string::npos)
                return true;
        return false;
    };
    for (const std::string &symbol : expected.noRuntimeCall)
        report.check(!called(symbol), name + ": the optimized code never calls " + symbol, "");
    for (const std::string &symbol : expected.runtimeCall)
        report.check(called(symbol), name + ": the optimized code calls " + symbol, "");
}

void checkCycleVerdicts(const SqtExpectations &expected, const std::string &name,
                        const std::string &dump, TestReport &report) {
    for (const std::string &entry : expected.mayCycle) { // "Name yes"
        size_t space = entry.rfind(' ');
        std::string line = "may_cycle " + entry.substr(0, space) + ": " + entry.substr(space + 1);
        bool found = false;
        for (const std::string &actual : splitLines(dump))
            found = found || actual == line;
        report.check(found, name + ": " + line, "stderr: " + dump.substr(0, 400));
    }
}

std::string shortened(const std::vector<std::string> &lines, bool found) {
    std::string detail = found ? "" : "no such function in the optimized LLVM IR";
    for (const std::string &line : lines)
        detail += line.substr(0, 160) + " | ";
    return detail;
}

void checkFunctions(const SqtExpectations &expected, const std::string &name, const std::string &ir,
                    TestReport &report) {
    for (const std::string &text : expected.noFunctions) {
        std::string defined;
        for (const std::string &line : splitLines(ir))
            if (line.compare(0, 7, "define ") == 0 && line.find(text) != std::string::npos)
                defined += line.substr(0, 120) + " | ";
        report.check(defined.empty(), name + ": no function `" + text + "` is compiled", defined);
    }
    for (const std::string &function : expected.noLoopLoads) {
        bool found = false;
        std::vector<std::string> loads = loopLoadLines(ir, function, found);
        report.check(found && loads.empty(),
                     name + ": @" + function + " loads no array header in a loop",
                     shortened(loads, found));
    }
    for (const std::string &function : expected.uncheckedLoops) {
        std::vector<std::string> lines;
        bool found = functionLines(ir, function, lines), versioned = false;
        for (const std::string &line : lines)
            versioned = versioned || line.find(".unchecked") != std::string::npos;
        report.check(versioned, name + ": @" + function + " has a loop without bounds checks",
                     found ? "" : "no such function in the optimized LLVM IR");
    }
    for (const std::string &function : expected.noCalls) {
        bool found = false;
        std::vector<std::string> calls = callLines(ir, function, found);
        report.check(found && calls.empty(), name + ": @" + function + " calls no sqt.* function",
                     shortened(calls, found));
    }
}

} // namespace

void checkCompiledCode(const SqtExpectations &expected, const std::string &name,
                       const backend::JitOptions &options,
                       const std::function<ProcessResult(const backend::JitOptions &)> &run,
                       TestReport &report) {
    backend::JitOptions llvm = options, cycles = options;
    llvm.dumpLLVM = true;
    cycles.dumpCycles = true;
    if (!expected.noRuntimeCall.empty() || !expected.runtimeCall.empty())
        checkRuntimeCalls(expected, name, run(llvm).err, report);
    if (!expected.mayCycle.empty())
        checkCycleVerdicts(expected, name, run(cycles).err, report);
    if (!expected.noCalls.empty() || !expected.noLoopLoads.empty() || !expected.noFunctions.empty() ||
        !expected.uncheckedLoops.empty())
        checkFunctions(expected, name, run(llvm).err, report);
#if !defined(SAQUT_ASAN_BUILD) && !defined(SAQUT_TSAN_BUILD)
    if (expected.maxIrLines != 0) {
        size_t lines = splitLines(run(llvm).err).size();
        report.check(lines <= static_cast<size_t>(expected.maxIrLines),
                     name + ": the compiled code stays within " +
                         std::to_string(expected.maxIrLines) + " IR lines",
                     std::to_string(lines) + " lines");
    }
#endif
}

} // namespace saqut::driver
