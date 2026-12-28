// Which values the sender may give away, and the check of one `send` / `spawn` argument
// (DECISIONS.md K-120/24b).
#include "compiler/OwnershipWalker.h"

namespace saqut::compiler::ownership {

// Does every `yield` that leaves the value expression around `node` give an owned value? A block
// without a `yield` returns or panics, so it gives no value at all.
bool Walker::yieldsOwned(const SyntaxNode &node) const {
    if (compilerMutation() == 590) // mutation 590: what a block yields is not looked at
        return true;
    if (node.kind == NodeKind::Yield)
        return isOwned(*node.children[0]);
    if (isValueExpression(node.kind) || node.kind == NodeKind::Lambda) // its `yield`s are its own
        return true;
    for (const SyntaxNode *child : node.children)
        if (child != nullptr && !yieldsOwned(*child))
            return false;
    return true;
}

bool Walker::isValueExpression(NodeKind kind) {
    switch (kind) {
    case NodeKind::Catch:
    case NodeKind::Else:
    case NodeKind::IfExpression:
    case NodeKind::SwitchExpression:
    case NodeKind::WhileExpression:
    case NodeKind::ForExpression:
    case NodeKind::ForEachExpression:
        return true;
    default:
        return false;
    }
}

// `text as byte[]` / `as uint[]`: the conversion copies, so its result is a new array. Every other
// conversion that can have a movable type hands on its operand.
bool Walker::isCopyingConversion(const SyntaxNode &node) const {
    return node.kind == NodeKind::Cast && typeOf(*node.children[0]) == Ty::String &&
           isMovableTy(typeOf(node));
}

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
    case NodeKind::Cast: // mutation 760: a converted value is nobody's
        return isCopyingConversion(node) ? compilerMutation() != 760 : isOwned(*node.children[0]);
    case NodeKind::WhileExpression: // a loop collects what it yields into a new array
    case NodeKind::ForExpression:
    case NodeKind::ForEachExpression:
        return compilerMutation() != 761; // mutation 761: the collected array is nobody's
    case NodeKind::Paren:
    case NodeKind::MoveArgument:
        return isOwned(*node.children[0]);
    case NodeKind::Propagate: // `f()?` is as owned as the `Result` it opens
        return isOwned(*node.children[0]) && compilerMutation() != 591; // mutation 591: never
    case NodeKind::Catch:
    case NodeKind::Else:
        return isOwned(*node.children[0]) && yieldsOwned(*node.children[1]);
    case NodeKind::IfExpression:
    case NodeKind::SwitchExpression:
        for (size_t i = 1; i < node.children.size(); ++i) {
            const SyntaxNode &branch = *node.children[i];
            bool isElseIf = branch.kind == NodeKind::IfExpression;
            if (!(isElseIf ? isOwned(branch) : yieldsOwned(branch)))
                return false;
        }
        return true;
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
        if (heldByDefer(*value, index))
            return;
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
    if (heldByDefer(node, index))
        return false;
    if (static_cast<size_t>(index) < lambdaBase_) {
        error(DiagnosticCode::MoveNotOwned, node,
              std::string(inDefer_ ? "a `defer`" : "a lambda") + " cannot move `" +
                  std::string(node.text) +
                  "`, a variable of the enclosing function",
              "write `copy`");
        return false;
    }
    state_.variables[index].movedBy = by;
    return true;
}

} // namespace saqut::compiler::ownership
