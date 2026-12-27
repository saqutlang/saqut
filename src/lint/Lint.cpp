// See Lint.h.
#include "lint/Lint.h"

#include <algorithm>

namespace saqut::lint {

std::vector<Finding> lintTree(const frontend::SourceFile &source,
                              const frontend::SyntaxNode &unit) {
    std::vector<Finding> findings;
    LintFile file{source, unit, findings};
    checkNames(file);
    checkSizes(file);
    checkNesting(file);
    checkBooleanComparisons(file);
    checkElseAfterJump(file);
    checkCommentedCode(file);
    std::stable_sort(findings.begin(), findings.end(),
                     [](const Finding &a, const Finding &b) { return a.offset < b.offset; });
    return findings;
}

} // namespace saqut::lint
