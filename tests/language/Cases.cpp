// See Cases.h.
#include "Cases.h"

#include <cstdio>

namespace saqut::language::testing {

namespace {
int failureCount = 0;
int checkCount = 0;
} // namespace

void check(bool condition, const std::string &what, const char *file, int line) {
    ++checkCount;
    if (condition)
        return;
    ++failureCount;
    fprintf(stderr, "%s:%d: failed: %s\n", file, line, what.c_str());
}

int failures() { return failureCount; }
int checks() { return checkCount; }

Case load(const std::map<std::string, std::string> &files) {
    Case result;
    std::map<std::string, std::string> texts;
    for (const auto &[name, marked] : files) {
        std::string &text = texts[name];
        for (size_t i = 0; i < marked.size(); ++i) {
            if (marked[i] == '$' && i + 1 < marked.size() && isdigit(marked[i + 1]))
                result.marks[name][marked[++i] - '0'] = text.size();
            else
                text += marked[i];
        }
    }
    auto reader = [texts](const std::string &path,
                          std::string &error) -> std::optional<std::string> {
        auto found = texts.find(path);
        if (found != texts.end())
            return found->second;
        error = "no such file";
        return std::nullopt;
    };
    result.analysis = Analysis::analyze("main.sqt", reader);
    return result;
}

} // namespace saqut::language::testing
