// What is reached through the value of a `lock` block stays in the block (DECISIONS.md K-121/13),
// and only values nobody else holds are put into it: otherwise two threads would share a writable
// object. Both directions are compile errors; the rule is strict where the body of a called
// function would have to be trusted.
#include "compiler/CompilerMutation.h"
#include "compiler/OwnershipWalker.h"

namespace saqut::compiler::ownership {

namespace {

// A reference into the protected value that could be kept: a struct, array or class instance.
bool isHeld(Ty type) { return isMovableTy(type); }

} // namespace

void Walker::escape(const SyntaxNode &node, const std::string &what) {
    if (compilerMutation() == 207) // mutation 207: the value may leave the lock block
        return;
    error(DiagnosticCode::LockEscape, node, what, "take a `copy` of what has to leave");
}

void Walker::lockBlock(const SyntaxNode &node) {
    walk(*node.children[0]);
    size_t mark = state_.variables.size();
    lockFloors_.push_back(mark);
    Ty mutex = typeOf(*node.children[0]);
    declare(std::string(node.text), false);
    if (isMutexTy(mutex) && isHeld(mutex.parameters()[0]))
        state_.variables.back().lock = static_cast<int>(lockFloors_.size());
    walk(*node.children[1]);
    state_.variables.resize(mark);
    lockFloors_.pop_back();
}

// Which lock block's value the expression may refer into; 0: none.
int Walker::derived(const SyntaxNode &node) const {
    if (lockFloors_.empty() || node.kind == NodeKind::CopyArgument)
        return 0;
    if (node.kind == NodeKind::Name) {
        int index = localOf(node);
        return index < 0 ? 0 : state_.variables[index].lock;
    }
    if (node.kind == NodeKind::Member || node.kind == NodeKind::Index)
        return isHeld(typeOf(node)) ? derived(*node.children[0]) : 0;
    if (node.kind == NodeKind::Call) { // only a builtin member hands out what its receiver holds
        const SyntaxNode &callee = *node.children[0];
        if (callee.kind == NodeKind::Member && program_.builtinMembers.count(&callee) != 0 &&
            isHeld(typeOf(node)))
            return derived(*callee.children[0]);
        return 0;
    }
    int lock = 0;
    for (const SyntaxNode *child : node.children)
        if (child != nullptr)
            lock = std::max(lock, derived(*child));
    return lock;
}

// A value that nothing outside can still be holding.
bool Walker::isFresh(const SyntaxNode &node) const {
    Ty type = typeOf(node);
    if (type != Ty::Error && !isHeld(type))
        return true;
    switch (node.kind) {
    case NodeKind::CopyArgument:
    case NodeKind::Null:
        return true;
    case NodeKind::Call: { // `receive` and `T.create`; another function could return an alias
        const SyntaxNode &callee = *node.children[0];
        if (callee.kind != NodeKind::Member)
            return false;
        auto builtin = program_.builtinMembers.find(&callee);
        if (builtin != program_.builtinMembers.end())
            return builtin->second == BuiltinMember::TypeCreate;
        return callee.text == "receive" && isChannelTy(typeOf(*callee.children[0]));
    }
    case NodeKind::StructLiteral:
    case NodeKind::ArrayLiteral:
    case NodeKind::Paren:
    case NodeKind::Binary:
        for (const SyntaxNode *child : node.children)
            if (child != nullptr && !isFresh(*child))
                return false;
        return true;
    default: // a field initializer of a literal
        return node.children.size() > 0 && type == Ty::Error && isFresh(*node.children.back());
    }
}

// The lock of the object an assignment target lives in (`x.a[0] = v`: the lock of `x`).
int Walker::rootLock(const SyntaxNode &node) const {
    if (node.kind == NodeKind::Member || node.kind == NodeKind::Index)
        return rootLock(*node.children[0]);
    int index = localOf(node);
    return index < 0 ? 0 : state_.variables[index].lock;
}

void Walker::checkLockStore(const SyntaxNode &node) {
    if (lockFloors_.empty())
        return;
    const SyntaxNode &target = *node.children[0];
    const SyntaxNode &value = *node.children[1];
    int from = derived(value);
    if (target.kind == NodeKind::Name) {
        int index = localOf(target);
        bool outside =
            index < 0 || (from > 0 && static_cast<size_t>(index) < lockFloors_[from - 1]);
        if (from > 0 && outside)
            escape(value, "a value of the lock block cannot be assigned outside of it");
        else if (index >= 0 && state_.variables[index].lock > 0 && from == 0 && !isFresh(value))
            escape(value, "only a new value or a `copy` can be put into the protected value");
        if (index >= 0 && static_cast<size_t>(index) >= lockFloors_.front() && from > 0)
            state_.variables[index].lock = from;
        return;
    }
    int into = rootLock(target);
    if (from > 0 && into != from)
        escape(value, "a value of the lock block cannot be stored outside of it");
    else if (into > 0 && from == 0 && isHeld(typeOf(value)) && !isFresh(value))
        escape(value, "only a new value or a `copy` can be put into the protected value");
}

void Walker::checkLockCall(const SyntaxNode &node) {
    if (lockFloors_.empty())
        return;
    const SyntaxNode &callee = *node.children[0];
    bool builtin = node.kind == NodeKind::Call && callee.kind == NodeKind::Member &&
                   program_.builtinMembers.count(&callee) != 0 &&
                   program_.sendCalls.count(&node) == 0;
    int receiver = builtin ? derived(*callee.children[0]) : 0;
    for (size_t i = 1; i < node.children.size(); ++i) {
        const SyntaxNode &argument = *node.children[i];
        int from = derived(argument);
        if (builtin && receiver > 0) { // `s.items.push(v)` stores, `s.items.map(f)` hands out
            if (argument.kind == NodeKind::Lambda)
                escape(argument, "a lambda cannot take values of the lock block");
            else if (from != receiver && isHeld(typeOf(argument)) && !isFresh(argument))
                escape(argument,
                       "only a new value or a `copy` can be put into the protected value");
        } else if (from > 0) {
            escape(argument, "a value of the lock block cannot be passed on");
        }
    }
}

void Walker::checkLockResult(const SyntaxNode &node) {
    for (const SyntaxNode *child : node.children)
        if (child != nullptr && derived(*child) > 0)
            escape(*child, "a value of the lock block cannot be returned");
}

void Walker::checkLockLambda(const SyntaxNode &node) {
    if (lockFloors_.empty())
        return;
    if (node.kind == NodeKind::Name) {
        int index = localOf(node);
        if (index >= 0 && state_.variables[index].lock > 0)
            escape(node, "a lambda cannot capture a value of the lock block");
    }
    for (const SyntaxNode *child : node.children)
        if (child != nullptr)
            checkLockLambda(*child);
}

} // namespace saqut::compiler::ownership
