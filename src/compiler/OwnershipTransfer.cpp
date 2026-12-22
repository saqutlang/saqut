// Which values the sender may give away, and the check of one `send` / `spawn` argument
// (DECISIONS.md K-120/24b).
#include "compiler/OwnershipWalker.h"

namespace saqut::compiler::ownership {

// Is the value of this expression one nobody else holds, as far as this function can tell?
bool Walker::isOwned(const SyntaxNode &node) const {
    if (compilerMutation() == 196) // mutation 196: every expression counts as owned
        return true;
    switch (node.kind) {
    case NodeKind::StructLiteral:
    case NodeKind::ArrayLiteral:
    case NodeKind::CopyArgument:
    case NodeKind::Null:
        return true;
    case NodeKind::Paren:
    case NodeKind::MoveArgument:
        return isOwned(*node.children[0]);
    case NodeKind::Binary:
        return node.text == "??" && isOwned(*node.children[0]) && isOwned(*node.children[1]);
    case NodeKind::Call: // a function or method result (K-120/24b); a getter's alias panics at run
                         // time
        return true;
    default:
        return false;
    }
}

std::string Walker::sourceText(const SyntaxNode &node) {
    if (node.kind == NodeKind::Name)
        return std::string(node.text);
    if (node.kind == NodeKind::Member) {
        std::string base = sourceText(*node.children[0]);
        if (base != "this value")
            return base + "." + std::string(node.text);
    }
    return "this value";
}

// One argument of `send` / `spawn`.
void Walker::transfer(const SyntaxNode &argument, const char *by) {
    if (argument.kind == NodeKind::ShareArgument) {
        share(argument);
        return;
    }
    bool isCopy = argument.kind == NodeKind::CopyArgument;
    bool isMove = argument.kind == NodeKind::MoveArgument;
    const SyntaxNode *value = &argument;
    while (value->kind == NodeKind::Paren || value->kind == NodeKind::MoveArgument ||
           value->kind == NodeKind::CopyArgument)
        value = value->children[0];
    walk(*value);
    if (isCopy && quiet_ == 0)
        program_.crossingCopies.insert(&argument);
    if (isCopy || typeOf(argument).isShared()) // a shared value is passed on as it is
        return;
    int index = localOf(*value);
    if (!isMovableTy(typeOf(argument))) {
        if (isMove && index >= 0)
            moveLocal(*value, index, by);
        return;
    }
    std::string text = sourceText(*value);
    if (index >= 0) {
        const Variable &variable = state_.variables[index];
        // mutation 267: a new value assigned to a captured local can be given away again
        bool held = variable.captured && compilerMutation() != 267;
        if ((!variable.owned || held) &&
            compilerMutation() != 197) { // mutation 197: borrowed values may be moved
            if (isMove)
                error(DiagnosticCode::MoveNotOwned, argument,
                      std::string("cannot `move` the borrowed ") +
                          (variable.parameter ? "parameter" : "value") + " `" + text + "`",
                      "write `copy " + text + "`");
            else
                error(DiagnosticCode::SendNotOwned, argument,
                      "`" + text + "` is borrowed; write `copy " + text + "`");
            return;
        }
        if (moveLocal(*value, index, by) && quiet_ == 0)
            program_.transfers[&argument] = Transfer::MoveLocal;
        return;
    }
    if (!isOwned(*value) && compilerMutation() != 197) {
        error(isMove ? DiagnosticCode::MoveNotOwned : DiagnosticCode::SendNotOwned, argument,
              "`" + text + "` is not owned here; write `copy " + text + "`");
        return;
    }
    if (quiet_ == 0)
        program_.transfers[&argument] = Transfer::Temporary;
}

bool Walker::moveLocal(const SyntaxNode &node, int index, const char *by) {
    if (static_cast<size_t>(index) < lambdaBase_) {
        error(DiagnosticCode::MoveNotOwned, node,
              "a lambda cannot move `" + std::string(node.text) +
                  "`, a variable of the enclosing function",
              "write `copy`");
        return false;
    }
    state_.variables[index].movedBy = by;
    return true;
}

} // namespace saqut::compiler::ownership
