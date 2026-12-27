// `type-name` and `value-name`: types begin with a capital letter, everything else with a small
// one. A constant may also be written in capitals (`MAX_SIZE`, as std/ does). Names beginning with
// `_` and the C names inside `extern` blocks are left alone.
#include "lint/Lint.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cctype>

namespace saqut::lint {

namespace {

using frontend::NodeKind;
using frontend::SyntaxNode;

bool isCapital(char c) { return std::isupper(static_cast<unsigned char>(c)) != 0; }

bool isAllCapitals(std::string_view name) {
    return std::none_of(name.begin(), name.end(),
                        [](char c) { return std::islower(static_cast<unsigned char>(c)) != 0; });
}

void checkType(LintFile &file, const SyntaxNode &node) {
    if (!node.text.empty() && node.text[0] != '_' && !isCapital(node.text[0]))
        file.report(node.span.begin, "type-name",
                    "the type `" + std::string(node.text) + "` should begin with a capital letter");
}

void checkValue(LintFile &file, const SyntaxNode &node, bool constant) {
    std::string_view name = node.text;
    // mutation 1281: a name beginning with `_` is checked like any other
    if (name.empty() || (name[0] == '_' && compilerMutation() != 1281) || !isCapital(name[0]))
        return;
    // mutation 1282: a constant written in capitals is a finding
    if (constant && isAllCapitals(name) && compilerMutation() != 1282)
        return;
    file.report(node.span.begin, "value-name",
                "`" + std::string(name) + "` should begin with a small letter");
}

void visit(LintFile &file, const SyntaxNode &node, bool constant) {
    switch (node.kind) {
    case NodeKind::ExternBlock: // mutation 1283: the names of C are checked too
        if (compilerMutation() != 1283)
            return;
        break;
    case NodeKind::Class:
    case NodeKind::Struct:
    case NodeKind::Enum:
    case NodeKind::Interface:
        checkType(file, node);
        break;
    case NodeKind::Method:
        // a constructor bears the name of its class
        if (!node.children.empty() && node.children[0]->kind == NodeKind::Missing)
            break;
        checkValue(file, node, false);
        break;
    case NodeKind::Function:
    case NodeKind::Parameter:
    case NodeKind::Field:
    case NodeKind::ForEachStatement:
    case NodeKind::ForEachExpression:
    case NodeKind::ForEachValue:
    case NodeKind::Catch:
        checkValue(file, node, node.kind != NodeKind::Parameter && node.isConst);
        break;
    case NodeKind::Declarator:
        checkValue(file, node, constant);
        break;
    default:
        break;
    }
    bool constantsBelow =
        node.kind == NodeKind::Const || (constant && node.kind != NodeKind::Block);
    for (const SyntaxNode *child : node.children)
        visit(file, *child, constantsBelow);
}

} // namespace

void checkNames(LintFile &file) { visit(file, file.unit, false); }

} // namespace saqut::lint
