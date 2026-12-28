// `share x` freezes a local (DECISIONS.md K-120/14, K-121/10): from there on, on every path, only
// numbers, strings and the like may be read out of it, and copies taken.
#include "compiler/OwnershipWalker.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::ownership {

// The frozen local an expression reads from, -1: none.
int Walker::frozenRoot(const SyntaxNode &node) const {
    if (node.kind == NodeKind::Member || node.kind == NodeKind::Index)
        return frozenRoot(*node.children[0]);
    int index = localOf(node);
    return index >= 0 && state_.variables[index].frozen ? index : -1;
}

// `x.a[i].n` and `copy x.a` of a frozen `x` are reads; true: the node is done.
bool Walker::walkFrozenRead(const SyntaxNode &node) {
    if (node.kind == NodeKind::CopyArgument && frozenRoot(*node.children[0]) >= 0)
        return true;
    if ((node.kind == NodeKind::Member || node.kind == NodeKind::Index) && frozenRoot(node) >= 0) {
        Ty type = typeOf(node);
        if (type == Ty::Error || isMovableTy(type))
            return false; // a struct or array inside: handled like the local itself
        if (node.kind == NodeKind::Index)
            walk(*node.children[1]);
        return true;
    }
    if (node.kind == NodeKind::Name && frozenRoot(node) >= 0 &&
        compilerMutation() != 208) { // mutation 208: a shared local stays writable
        error(DiagnosticCode::WriteAfterShare, node,
              "`" + std::string(node.text) + "` is shared: only its values can be read",
              "`copy` it to get a value you can write");
        return true;
    }
    return false;
}

void Walker::checkFrozenWrite(const SyntaxNode &target) {
    if (target.kind == NodeKind::Name || frozenRoot(target) < 0 || compilerMutation() == 208)
        return;
    const SyntaxNode *root = &target;
    while (root->kind == NodeKind::Member || root->kind == NodeKind::Index)
        root = root->children[0];
    error(DiagnosticCode::WriteAfterShare, target,
          "`" + std::string(root->text) + "` is written after `share`",
          "`copy` it before sharing to keep a writable value");
}

void Walker::share(const SyntaxNode &argument) {
    const SyntaxNode &value = *argument.children[0];
    int index = localOf(value);
    if (index < 0)
        return; // reported by the type checker (ShareNotLocal)
    Variable &variable = state_.variables[index];
    // Frozen on every path: only another reference. Frozen on some (a branch, an earlier round of a
    // loop): this `share` freezes where that one did not run, and the runtime freezes only once
    // (K-125/6).
    if (variable.frozenAlways)
        return;
    if (variable.movedBy != nullptr) {
        use(value);
        return;
    }
    if (heldByDefer(value, index))
        return;
    bool held = variable.captured && compilerMutation() != 267;
    if ((!variable.owned || held) && compilerMutation() != 197) {
        error(DiagnosticCode::MoveNotOwned, argument,
              "`" + std::string(value.text) + "` is borrowed; write `copy " +
                  std::string(value.text) + "`");
        return;
    }
    if (static_cast<size_t>(index) < lambdaBase_) {
        error(DiagnosticCode::MoveNotOwned, argument,
              std::string(inDefer_ ? "a `defer`" : "a lambda") + " cannot share `" +
                  std::string(value.text) +
                  "`, a variable of the enclosing function",
              "write `copy`");
        return;
    }
    variable.frozen = variable.frozenAlways = true;
    if (quiet_ == 0)
        program_.transfers[&argument] = Transfer::Share;
}

} // namespace saqut::compiler::ownership
