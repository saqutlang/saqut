// `saqut lint`: how the code looks (DECISIONS.md K-186). It only needs the syntax tree of one
// file; nothing is type checked and nothing is changed. A rule is one small function; the limits
// of the rules are in Limits.h.
#pragma once

#include "frontend/SourceFile.h"
#include "frontend/SyntaxTree.h"

#include <string>
#include <vector>

namespace saqut::lint {

struct Finding {
    size_t offset = 0;     // into the file's text
    const char *rule = ""; // the stable name of the rule, `long-function`
    std::string message;
};

struct LintFile {
    const frontend::SourceFile &source;
    const frontend::SyntaxNode &unit;
    std::vector<Finding> &findings;
    void report(size_t offset, const char *rule, std::string message) {
        findings.push_back({offset, rule, std::move(message)});
    }
};

void checkNames(LintFile &file);
void checkSizes(LintFile &file);
void checkNesting(LintFile &file);
void checkBooleanComparisons(LintFile &file);
void checkElseAfterJump(LintFile &file);
void checkCommentedCode(LintFile &file);

// All rules, the findings sorted by position.
std::vector<Finding> lintTree(const frontend::SourceFile &source, const frontend::SyntaxNode &unit);

} // namespace saqut::lint
