// tests/rcopt/*.hir: the rc-opt pass removes exactly the stated pairs and does not run at -O0 or
// with --no-rc-opt.
#include "driver/HirTests.h"

#include "driver/HirDriver.h"
#include "driver/HirSource.h"

#include <cstdio>
#include <sstream>

namespace saqut::driver {

namespace {

// The value of the `; TAG: value` line, else `fallback`.
std::string headerField(const std::string &text, const char *tag, const char *fallback) {
    std::string key = std::string("; ") + tag + ": ";
    auto at = text.find(key);
    if (at == std::string::npos)
        return fallback;
    auto end = text.find('\n', at);
    return text.substr(at + key.size(), end - at - key.size());
}

std::string remainingCounts(const std::string &printed) {
    int retains = 0, releases = 0;
    std::istringstream stream(printed);
    for (std::string line; std::getline(stream, line);) {
        auto begin = line.find_first_not_of(' ');
        if (begin == std::string::npos)
            continue;
        if (line.compare(begin, 7, "retain ") == 0)
            ++retains;
        if (line.compare(begin, 8, "release ") == 0)
            ++releases;
    }
    char text[64];
    std::snprintf(text, sizeof text, "retain=%d release=%d", retains, releases);
    return text;
}

// -O0 and --no-rc-opt: the pass never runs
void checkPassStaysOff(const std::string &path, const std::string &name,
                       const backend::JitOptions &options, TestReport &report) {
    for (int mode = 0; mode < 2; ++mode) {
        std::string error;
        auto module = loadHir(path, error);
        backend::JitOptions off = options;
        if (mode == 0)
            off.optLevel = 0;
        else
            off.rcOpt = false;
        auto stats = applyRcOpt(*module, off);
        report.check(stats.pairs() == 0 && hir::print(*module) == hir::print(*loadHir(path, error)),
                     "rcopt: " + name +
                         (mode == 0 ? " does not run at -O0" : " does not run with --no-rc-opt"),
                     "the pass ran anyway");
    }
}

void testFile(const std::string &path, const std::string &name, const backend::JitOptions &options,
              TestReport &report) {
    std::string text, error;
    readFile(path, text);
    auto module = loadHir(path, error);
    if (!module) {
        report.check(false, "rcopt: " + name, error);
        return;
    }
    backend::JitOptions optimizing = options;
    optimizing.optLevel = 3;
    optimizing.rcOpt = true;
    auto stats = applyRcOpt(*module, optimizing);
    std::string remaining = remainingCounts(hir::print(*module));
    std::string ruleA = headerField(text, "RULE_A", "?"), ruleB = headerField(text, "RULE_B", "?"),
                ruleC = headerField(text, "RULE_C", "0"),
                wanted = headerField(text, "REMAINING", "?");
    std::string detail = "removed A=" + std::to_string(stats.adjacent) +
                         " B=" + std::to_string(stats.interval) +
                         " C=" + std::to_string(stats.moved) + ", remaining " + remaining;
    report.check(
        std::to_string(stats.adjacent) == ruleA && std::to_string(stats.interval) == ruleB &&
            std::to_string(stats.moved) == ruleC && wanted == remaining,
        "rcopt: " + name,
        detail + "; expected A=" + ruleA + " B=" + ruleB + " C=" + ruleC + " remaining " + wanted);
    checkPassStaysOff(path, name, options, report);
}

} // namespace

void runRcOptTests(const backend::JitOptions &options, const std::filesystem::path &root,
                   TestReport &report) {
    for (auto &path : listFiles(root / "tests" / "rcopt", ".hir"))
        testFile(path.string(), path.filename().string(), options, report);
}

} // namespace saqut::driver
