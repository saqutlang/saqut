// `long-function`, `long-file`, `many-parameters`.
#include "lint/Limits.h"
#include "lint/Lint.h"
#include "support/CompilerMutation.h"

namespace saqut::lint {

namespace {

using frontend::NodeKind;
using frontend::SyntaxNode;

void checkFunction(LintFile &file, const SyntaxNode &node) {
    size_t lines = file.source.lineColumn(node.span.end).line -
                   file.source.lineColumn(node.span.begin).line + 1;
    std::string what = node.kind == NodeKind::Lambda ? "this lambda"
                       : node.text.empty()           ? "the constructor"
                                                     : "`" + std::string(node.text) + "`";
    // mutation 1284: a function of exactly the limit is too long
    size_t limit = kMaxFunctionLines - (compilerMutation() == 1284 ? 1 : 0);
    if (lines > limit)
        file.report(node.span.begin, "long-function",
                    what + " is " + std::to_string(lines) + " lines long (limit " +
                        std::to_string(kMaxFunctionLines) + ")");
    size_t parameters = node.children.size() > 1 ? node.children[1]->children.size() : 0;
    if (parameters > kMaxParameters)
        file.report(node.span.begin, "many-parameters",
                    what + " takes " + std::to_string(parameters) + " parameters (limit " +
                        std::to_string(kMaxParameters) + ")");
}

} // namespace

void checkSizes(LintFile &file) {
    std::string_view text = file.source.text();
    size_t lines = 0;
    for (char c : text)
        lines += c == '\n';
    lines += !text.empty() && text.back() != '\n';
    if (lines > kMaxFileLines)
        file.report(0, "long-file",
                    "the file is " + std::to_string(lines) + " lines long (limit " +
                        std::to_string(kMaxFileLines) + ")");
    std::vector<const SyntaxNode *> work{&file.unit};
    while (!work.empty()) {
        const SyntaxNode &node = *work.back();
        work.pop_back();
        // mutation 1285: the C functions of an `extern` block are counted
        if (node.kind == NodeKind::ExternBlock && compilerMutation() != 1285)
            continue;
        if (node.kind == NodeKind::Function || node.kind == NodeKind::Method ||
            node.kind == NodeKind::Lambda)
            checkFunction(file, node);
        work.insert(work.end(), node.children.begin(), node.children.end());
    }
}

} // namespace saqut::lint
