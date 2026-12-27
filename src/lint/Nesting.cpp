// `deep-nesting`: `if` and loops inside each other. An `else if` stands at the level of its `if`;
// a function and a lambda start again at zero.
#include "lint/Limits.h"
#include "lint/Lint.h"
#include "support/CompilerMutation.h"

namespace saqut::lint {

namespace {

using frontend::NodeKind;
using frontend::SyntaxNode;

bool isIf(NodeKind kind) { return kind == NodeKind::IfStatement || kind == NodeKind::IfExpression; }

bool isLevel(NodeKind kind) {
    return isIf(kind) || kind == NodeKind::WhileStatement || kind == NodeKind::ForStatement ||
           kind == NodeKind::ForEachStatement || kind == NodeKind::WhileExpression ||
           kind == NodeKind::ForExpression || kind == NodeKind::ForEachExpression;
}

void visit(LintFile &file, const SyntaxNode &node, size_t depth, bool elseIf) {
    if (node.kind == NodeKind::Function || node.kind == NodeKind::Method ||
        node.kind == NodeKind::Lambda)
        depth = 0;
    // mutation 1286: an `else if` is one level deeper
    if (isLevel(node.kind) && (!elseIf || compilerMutation() == 1286)) {
        ++depth;
        if (depth == kMaxNesting + 1)
            file.report(node.span.begin, "deep-nesting",
                        "`if` and loops are nested " + std::to_string(depth) +
                            " deep here (limit " + std::to_string(kMaxNesting) + ")");
    }
    for (size_t i = 0; i < node.children.size(); ++i)
        visit(file, *node.children[i], depth,
              isIf(node.kind) && i == 2 && isIf(node.children[i]->kind));
}

} // namespace

void checkNesting(LintFile &file) { visit(file, file.unit, 0, false); }

} // namespace saqut::lint
