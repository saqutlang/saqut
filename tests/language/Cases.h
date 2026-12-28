// Small programs with cursor marks: `$1` .. `$9` are removed from the text and their offsets kept.
#pragma once

#include "language/Analysis.h"

#include <map>
#include <memory>
#include <sstream>
#include <string>

namespace saqut::language::testing {

struct Case {
    std::unique_ptr<Analysis> analysis;
    std::map<std::string, std::map<int, size_t>> marks; // file -> mark -> offset
    const frontend::SourceFile &file(const std::string &name = "main.sqt") const {
        return *analysis->file(name);
    }
    size_t at(int mark, const std::string &name = "main.sqt") const {
        return marks.at(name).at(mark);
    }
};

// `files`: name -> text with marks; "main.sqt" is the entry.
Case load(const std::map<std::string, std::string> &files);

template <typename T> std::string show(const T &value) {
    std::ostringstream stream;
    if constexpr (requires { stream << value; }) {
        stream << value;
    } else { // a list: one item per `[..]`
        for (const auto &item : value)
            stream << '[' << item << ']';
    }
    return stream.str();
}

void check(bool condition, const std::string &what, const char *file, int line);
int failures();
int checks();
#define CHECK(condition)                                                                           \
    saqut::language::testing::check((condition), #condition, __FILE__, __LINE__)
// A failure also writes both values (each side is evaluated once).
#define CHECK_EQ(a, b)                                                                             \
    do {                                                                                           \
        const auto actualValue = (a);                                                              \
        const auto expectedValue = (b);                                                            \
        const bool equal = actualValue == expectedValue;                                           \
        saqut::language::testing::check(                                                           \
            equal,                                                                                 \
            equal ? std::string()                                                                  \
                  : std::string(#a " == " #b) +                                                    \
                        "\n  got:      " + saqut::language::testing::show(actualValue) +           \
                        "\n  expected: " + saqut::language::testing::show(expectedValue),          \
            __FILE__, __LINE__);                                                                   \
    } while (0)

void testDefinitions();
void testHover();
void testCompletions();
void testImports();
void testStatics();
void testWarnings();

} // namespace saqut::language::testing
