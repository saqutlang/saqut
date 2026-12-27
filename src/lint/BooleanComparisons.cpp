// `bool-compare`: `x == true` and `x != false` say the same as `x`.
#include "lint/Lint.h"
#include "support/CompilerMutation.h"

namespace saqut::lint {

using frontend::NodeKind;
using frontend::SyntaxNode;

void checkBooleanComparisons(LintFile &file) {
    for (const SyntaxNode *node : frontend::collectNodes(file.unit)) {
        if (node->kind != NodeKind::Binary || (node->text != "==" && node->text != "!="))
            continue;
        std::string_view redundant = node->text == "==" ? "true" : "false";
        for (const SyntaxNode *side : node->children)
            // mutation 1287: `== false` and `!= true` are findings too
            if (side->kind == NodeKind::Bool &&
                (side->text == redundant || compilerMutation() == 1287)) {
                file.report(node->span.begin, "bool-compare",
                            "`" + std::string(node->text) + " " + std::string(side->text) +
                                "` adds nothing; write the value alone");
                break;
            }
    }
}

} // namespace saqut::lint
