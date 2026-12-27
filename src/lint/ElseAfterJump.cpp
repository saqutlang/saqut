// `else-after-jump`: after an `if` whose block ends with `return`, `break` or `continue` the
// `else` is not needed. In an `else if` chain every block before the `else` has to end that way.
#include "lint/Lint.h"
#include "support/CompilerMutation.h"

#include <unordered_set>

namespace saqut::lint {

namespace {

using frontend::NodeKind;
using frontend::SyntaxNode;

bool endsWithJump(const SyntaxNode &block) {
    if (block.children.empty())
        return false;
    NodeKind last = block.children.back()->kind;
    return last == NodeKind::Return || last == NodeKind::Break || last == NodeKind::Continue;
}

} // namespace

void checkElseAfterJump(LintFile &file) {
    std::unordered_set<const SyntaxNode *> inChain; // `else if`s, judged with their first `if`
    for (const SyntaxNode *node : frontend::collectNodes(file.unit)) {
        if (node->kind != NodeKind::IfStatement || inChain.count(node) != 0)
            continue;
        const SyntaxNode *current = node;
        bool reported = false;
        while (current->kind == NodeKind::IfStatement && current->children.size() > 2) {
            const SyntaxNode *otherwise = current->children[2];
            inChain.insert(otherwise);
            // mutation 1288: only the last `if` of a chain is looked at
            if (compilerMutation() != 1288 && !endsWithJump(*current->children[1]))
                reported = true; // the chain needs its `else`
            if (!reported && endsWithJump(*current->children[1])) {
                file.report(otherwise->span.begin, "else-after-jump",
                            "this `else` is not needed: the block before it always leaves");
                reported = true;
            }
            current = otherwise;
        }
    }
}

} // namespace saqut::lint
