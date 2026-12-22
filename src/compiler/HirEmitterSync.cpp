// HIR generation: `mutex<T>(v)` and `lock (m as x) { }` (DECISIONS.md K-120/6, K-121/13). The
// backend knows no locks: both are calls of the std class __Mutex (std/sync.sqt); every way out of
// the block runs `unlock`.
#include "compiler/CompilerMutation.h"
#include "compiler/HirEmitter.h"

#include <functional>

namespace saqut::compiler {

using frontend::SyntaxNode;

// The empty mutex object exists; the value crosses into it like a `send`.
void HirEmitter::storeInNewMutex(const SyntaxNode &node, const Val &mutex) {
    const SyntaxNode &argument = *node.children[1];
    Ty mutexType = concrete(mutex.type);
    FunctionInfo &unlock = *program_.mutexMethods.at(&node).unlock;
    Val value = emitExpression(argument);
    locate(node);
    holdOperand(argument, value);
    releaseDeadLocals(node, {&argument});
    locate(node);
    emitTransferCheck(argument, value);
    value = convertTo(value, mutexType.parameters()[0]);
    builder_.call(methodFunction(unlock, mutexType), {mutex.value, value.value});
    releaseIfOwned(value);
    emptyMovedLocal(argument);
}

namespace {

// `x`, `x.a`, `x.a[i]`: a place inside the value of the lock variable `x`.
bool insideOf(const SyntaxNode &node, const std::string &locked) {
    if (node.kind == frontend::NodeKind::Name)
        return node.text == locked;
    if (node.kind == frontend::NodeKind::Member || node.kind == frontend::NodeKind::Index ||
        node.kind == frontend::NodeKind::Paren)
        return insideOf(*node.children[0], locked);
    return false;
}

} // namespace

// The runtime walks the protected value at an unlock (to mark what is new in it and to separate the
// strings it shares) only when the block can have changed what it references: a reference inside it
// is used other than as the base of a member or an element, a reference is assigned into it, or a
// built-in method of it takes a reference (no other code can be given the value: LockEscape).
bool HirEmitter::lockTouchesReferences(const SyntaxNode &node, const std::string &locked) const {
    using frontend::NodeKind;
    auto isReference = [&](const SyntaxNode &expression) {
        auto type = program_.types.find(&expression);
        return type == program_.types.end() || isReferenceTy(concrete(type->second));
    };
    // a chain that is only gone through: its bases are not uses, its indices are
    std::function<bool(const SyntaxNode &)> walk = [&](const SyntaxNode &at) -> bool {
        std::function<bool(const SyntaxNode &)> through = [&](const SyntaxNode &base) -> bool {
            if (base.kind == NodeKind::Name)
                return false;
            if (base.kind == NodeKind::Member || base.kind == NodeKind::Paren)
                return through(*base.children[0]);
            if (base.kind == NodeKind::Index)
                return through(*base.children[0]) || walk(*base.children[1]);
            return walk(base);
        };
        if (insideOf(at, locked)) {
            if (isReference(at))
                return true;
            return through(at);
        }
        if (at.kind == NodeKind::Member)
            return through(*at.children[0]);
        if (at.kind == NodeKind::Index)
            return through(*at.children[0]) || walk(*at.children[1]);
        if (at.kind == NodeKind::Assignment && insideOf(*at.children[0], locked)) {
            if (isReference(*at.children[0]))
                return true;
            return through(*at.children[0]) || walk(*at.children[1]);
        }
        if (at.kind == NodeKind::Call && at.children[0]->kind == NodeKind::Member) {
            const SyntaxNode &receiver = *at.children[0]->children[0];
            if (through(receiver))
                return true;
            for (size_t i = 1; i < at.children.size(); ++i)
                if ((insideOf(receiver, locked) && isReference(*at.children[i])) ||
                    walk(*at.children[i]))
                    return true;
            return false;
        }
        for (const SyntaxNode *child : at.children)
            if (child != nullptr && walk(*child))
                return true;
        return false;
    };
    return walk(node);
}

void HirEmitter::emitLock(const SyntaxNode &node) {
    pushScope();
    const TypedProgram::MutexMethods &methods = program_.mutexMethods.at(&node);
    Ty mutexType = concrete(typeOf(*node.children[0]));
    Ty valueType = mutexType.parameters()[0];
    Ty optional = Ty::optionalOf(valueType);
    Val source = emitExpression(*node.children[0]);
    hir::Var *mutex = declareLocal(mutexType, "lock.mutex");
    builder_.markVariableArtificial(mutex);
    storeIntoVariable(mutex, source, true);
    keepReference(mutex, mutexType);
    locate(node);
    Val handle = readBinding({mutex, mutexType});
    hir::Value *locked = builder_.call(methodFunction(*methods.lock, mutexType), {handle.value});
    hir::Block *fine = builder_.declareBlock(uniqueName("lock.held"));
    hir::Block *poisoned = builder_.declareBlock(uniqueName("lock.poisoned"));
    builder_.condBr(locked, fine, poisoned);
    startBlock(poisoned);
    emitPanic(node, 15); // PANIC_POISONED (src/runtime/rt.h)
    startBlock(fine);
    handle = readBinding({mutex, mutexType});
    hir::Value *stored = builder_.call(methodFunction(*methods.get, mutexType), {handle.value});
    hir::Var *content = declareLocal(optional, "lock.content");
    builder_.markVariableArtificial(content);
    storeIntoVariable(content,
                      {stored, isReferenceTy(optional) ? Own::Owned : Own::Plain, optional}, true);
    keepReference(content, optional);
    hir::Value *item = optionalGet(optional, content);
    hir::Var *variable = declareLocal(valueType, std::string(node.text));
    builder_.setVariableDebugName(variable, std::string(node.text));
    storeIntoVariable(
        variable, {item, isReferenceTy(valueType) ? Own::Borrowed : Own::Plain, valueType}, true);
    scopes_.back().names[std::string(node.text)] = {variable, valueType};
    keepReference(variable, valueType);
    scopes_.back().unlock = {mutex, mutexType, std::string(node.text), methods.unlock,
                             lockTouchesReferences(*node.children[1], std::string(node.text))};
    emitBlock(*node.children[1], false);
    popScope();
}

// Every exit of the lock block: fall through, `return`, `break`, `continue`.
void HirEmitter::emitUnlock(const Scope &scope) {
    if (scope.unlock.method == nullptr ||
        compilerMutation() == 206) // mutation 206: the lock is never released
        return;
    Val handle = readBinding({scope.unlock.mutex, scope.unlock.type});
    Val value = readBinding(scope.names.at(scope.unlock.name));
    if (!scope.unlock.touches)
        builder_.callRuntime(builder_.voidType(), "rt_mutex_untouched",
                             {builder_.refBits(hirType(scope.unlock.type), handle.value)});
    builder_.call(methodFunction(*scope.unlock.method, scope.unlock.type),
                  {handle.value, value.value});
}

} // namespace saqut::compiler
