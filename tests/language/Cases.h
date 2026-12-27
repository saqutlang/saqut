// Small programs with cursor marks: `$1` .. `$9` are removed from the text and their offsets kept.
#pragma once

#include "language/Analysis.h"

#include <map>
#include <memory>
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

void check(bool condition, const std::string &what, const char *file, int line);
int failures();
int checks();
#define CHECK(condition)                                                                           \
    saqut::language::testing::check((condition), #condition, __FILE__, __LINE__)
#define CHECK_EQ(a, b)                                                                             \
    saqut::language::testing::check((a) == (b), std::string(#a " == " #b), __FILE__, __LINE__)

void testDefinitions();
void testHover();
void testCompletions();
void testImports();
void testStatics();
void testWarnings();

} // namespace saqut::language::testing
