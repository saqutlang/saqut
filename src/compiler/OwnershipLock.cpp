// What is reached through the value of a `lock` block stays in the block (DECISIONS.md K-121/13),
// and only values nobody else holds are put into it: otherwise two threads would share a writable
// object. Both directions are compile errors; the rule is strict where the body of a called
// function would have to be trusted.
#include "compiler/OwnershipWalker.h"
#include "support/CompilerMutation.h"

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
    if (isMutexTy(mutex) && isHeld(mutex.parameters()[0])) {
        state_.variables.back().locks = lockBit(lockFloors_.size());
        state_.variables.back().sureLocks = lockBit(lockFloors_.size());
    }
    walk(*node.children[1]);
    state_.variables.resize(mark);
    lockFloors_.pop_back();
}

// Which lock blocks' values the expression may refer into.
Locks Walker::derived(const SyntaxNode &node) const {
    if (lockFloors_.empty() || node.kind == NodeKind::CopyArgument)
        return 0;
    // mutation 762: a copying conversion of a protected string still refers into the lock
    if (isCopyingConversion(node) && compilerMutation() != 762)
        return 0;
    if (node.kind == NodeKind::Name) {
        int index = localOf(node);
        return index < 0 ? 0 : state_.variables[index].locks;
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
    Locks locks = 0;
    for (const SyntaxNode *child : node.children)
        if (child != nullptr)
            locks |= derived(*child);
    return locks;
}

// What one part of a composed value allows: a new value that holds nothing protected allows all.
Locks Walker::surelyPart(const SyntaxNode &node) const {
    if (derived(node) == 0 && isFresh(node))
        return ~Locks{0};
    return surely(node);
}

// The lock blocks the value refers into on every path; a subset of `derived`.
Locks Walker::surely(const SyntaxNode &node) const {
    Locks locks = derived(node);
    if (locks == 0)
        return 0;
    switch (node.kind) {
    case NodeKind::Name:
        return state_.variables[localOf(node)].sureLocks;
    case NodeKind::Member:
    case NodeKind::Index:
    case NodeKind::Paren:
        return surely(*node.children[0]);
    case NodeKind::Call:
        return surely(*node.children[0]->children[0]);
    case NodeKind::FieldInitializer:
    case NodeKind::StructLiteral:
    case NodeKind::ArrayLiteral:
    case NodeKind::Binary: // `a ?? b`
        for (const SyntaxNode *child : node.children)
            locks &= surelyPart(*child);
        return locks;
    default:
        return 0;
    }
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
    case NodeKind::Cast:
        return isCopyingConversion(node) ? compilerMutation() != 762 : isFresh(*node.children[0]);
    case NodeKind::WhileExpression: // new arrays, but their elements may be held elsewhere
    case NodeKind::ForExpression:
    case NodeKind::ForEachExpression:
        return type.is(TyKind::Array) && !isHeld(type.element());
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

// The local an assignment target lives in (`x.a[0] = v`: `x`), -1: none.
int Walker::rootLocal(const SyntaxNode &node) const {
    if (node.kind == NodeKind::Member || node.kind == NodeKind::Index)
        return rootLocal(*node.children[0]);
    return localOf(node);
}

// How many variables were declared outside the innermost of these lock blocks.
size_t Walker::lockFloor(Locks locks) const {
    if ((locks & kDeepLocks) != 0)
        return lockFloors_.back();
    size_t depth = 0;
    for (; locks != 0; locks >>= 1)
        ++depth;
    return lockFloors_[depth - 1];
}

// The lock of which the variable at `index` is the block's own name, 0: an ordinary local.
Locks Walker::floorLocks(size_t index) const {
    for (size_t i = 0; i < lockFloors_.size(); ++i)
        if (lockFloors_[i] == index)
            return lockBit(i + 1);
    return 0;
}

void Walker::checkLockStore(const SyntaxNode &node) {
    if (lockFloors_.empty())
        return;
    const SyntaxNode &target = *node.children[0];
    if (target.kind == NodeKind::Name) {
        checkLockRebind(node);
        return;
    }
    const SyntaxNode &value = *node.children[1];
    Locks from = derived(value);
    int root = rootLocal(target);
    Locks into = root < 0 ? 0 : state_.variables[root].locks;
    Locks sure = root < 0 ? 0 : state_.variables[root].sureLocks;
    if (from != 0) {
        bool oneLock = isOneLock(from) && into == from;
        if (!oneLock)
            escape(value, "a value of the lock block cannot be stored outside of it");
        else if (sure != from || surely(value) != from)
            escape(value, "only a new value or a `copy` can be put into the protected value");
    } else if (into != 0 && isHeld(typeOf(value)) && !isFresh(value)) {
        escape(value, "only a new value or a `copy` can be put into the protected value");
    }
}

// `x = v`: the name moves to another value. The name of a lock block is the protected value itself.
void Walker::checkLockRebind(const SyntaxNode &node) {
    const SyntaxNode &value = *node.children[1];
    Locks from = derived(value);
    int index = localOf(*node.children[0]);
    if (index < 0 || (from != 0 && static_cast<size_t>(index) < lockFloor(from))) {
        if (from != 0)
            escape(value, "a value of the lock block cannot be assigned outside of it");
        return;
    }
    Locks own = floorLocks(index);
    if (compilerMutation() == 265) // mutation 265: the protected value may be replaced by another's
        own = 0;
    if (own != 0 && from != 0) {
        if (from != own)
            escape(value, "a value of the lock block cannot be stored outside of it");
        else if (!isOneLock(from) || surely(value) != from)
            escape(value, "only a new value or a `copy` can be put into the protected value");
        return;
    }
    if (from == 0 && state_.variables[index].sureLocks != 0 && !isFresh(value))
        escape(value, "only a new value or a `copy` can be put into the protected value");
    else
        rebindLocks(index, value);
}

void Walker::rebindLocks(int index, const SyntaxNode &value) {
    Variable &variable = state_.variables[index];
    if (static_cast<size_t>(index) < lockFloors_.front() || floorLocks(index) != 0)
        return;
    Locks from = derived(value);
    if (from != 0) {
        variable.locks = from;
        variable.sureLocks = surely(value);
    } else if (!isFresh(value)) {
        variable.locks = variable.sureLocks = 0; // only reachable when it was not surely protected
    }
}

void Walker::checkLockCall(const SyntaxNode &node) {
    if (lockFloors_.empty())
        return;
    const SyntaxNode &callee = *node.children[0];
    bool builtin = node.kind == NodeKind::Call && callee.kind == NodeKind::Member &&
                   program_.builtinMembers.count(&callee) != 0 &&
                   program_.sendCalls.count(&node) == 0;
    Locks receiver = builtin ? derived(*callee.children[0]) : 0;
    for (size_t i = 1; i < node.children.size(); ++i) {
        const SyntaxNode &argument = *node.children[i];
        Locks from = derived(argument);
        if (builtin && receiver != 0) { // `s.items.push(v)` stores, `s.items.map(f)` hands out
            if (argument.kind == NodeKind::Lambda) {
                escape(argument, "a lambda cannot take values of the lock block");
                continue;
            }
            if (!isHeld(typeOf(argument)) || (from == 0 && isFresh(argument)))
                continue;
            if (!isOneLock(from) || from != receiver || surely(argument) != from ||
                surely(*callee.children[0]) != from)
                escape(argument,
                       "only a new value or a `copy` can be put into the protected value");
        } else if (from != 0) {
            escape(argument, "a value of the lock block cannot be passed on");
        }
    }
}

void Walker::checkLockResult(const SyntaxNode &node) {
    for (const SyntaxNode *child : node.children)
        if (child != nullptr && derived(*child) != 0)
            escape(*child, "a value of the lock block cannot be returned");
}

void Walker::checkLockLambda(const SyntaxNode &node) {
    if (lockFloors_.empty())
        return;
    if (node.kind == NodeKind::Name) {
        int index = localOf(node);
        if (index >= 0 && state_.variables[index].locks != 0)
            escape(node, "a lambda cannot capture a value of the lock block");
    }
    for (const SyntaxNode *child : node.children)
        if (child != nullptr)
            checkLockLambda(*child);
}

} // namespace saqut::compiler::ownership
