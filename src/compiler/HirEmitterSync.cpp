// HIR generation: `mutex<T>(v)` and `lock (m as x) { }` (DECISIONS.md K-120/6, K-121/13). The
// backend knows no locks: both are calls of the std class __Mutex (std/sync.sqt); every way out of
// the block runs `unlock`.
#include "support/CompilerMutation.h"
#include "compiler/HirEmitter.h"

namespace saqut::compiler {

using frontend::SyntaxNode;

// The empty mutex object exists; the value crosses into it like a `send`, and its reference is the
// mutex's from here on.
void HirEmitter::storeInNewMutex(const SyntaxNode &node, Val &mutex) {
    const SyntaxNode &argument = *node.children[1];
    Ty mutexType = concrete(mutex.type);
    bool splits = mayBranch(argument); // the new handle then waits in a $variable
    Val handle = splits ? spill(mutex) : mutex;
    Val value = emitExpression(argument);
    if (splits)
        handle.value = builder_.optUnwrap(hirType(mutexType), handle.value);
    locate(node);
    holdOperand(argument, value);
    releaseDeadLocals(node, {&argument});
    locate(node);
    bool shared = isShareTransfer(argument);
    if (shared)
        emitTransferCheck(argument, value);
    const Val moved = value;
    value = convertTo(value, mutexType.parameters()[0]);
    hir::Value *bits = ownSlot(value);
    emptyMovedLocal(argument);
    if (!shared)
        emitTransferCheck(argument, moved);
    builder_.callRuntime(builder_.voidType(), "rt_mutex_unlock",
                         {builder_.refBits(hirType(mutexType), handle.value), bits});
    mutex.value = handle.value;
}

// A value the slot of the mutex holds as it is, not in a box of its own.
bool HirEmitter::isDirectSlot(Ty type) {
    type = concrete(type);
    return type == Ty::String || isHandleTy(type) || type.is(TyKind::Array) ||
           type.is(TyKind::Struct) || (type.is(TyKind::Optional) && isNativeOptional(type));
}

namespace {

bool names(const SyntaxNode &node, std::string_view name) {
    if (node.kind == frontend::NodeKind::Name && node.text == name)
        return true;
    for (const SyntaxNode *child : node.children)
        if (child != nullptr && names(*child, name))
            return true;
    return false;
}

} // namespace

// `lock (m as x)` where `m` is a `const` global, or a local or parameter the block never mentions:
// nothing can take its reference away, so the block needs none of its own (and no atomic retain and
// release).
bool HirEmitter::canBorrowMutex(const SyntaxNode &node) {
    const SyntaxNode &source = *node.children[0];
    if (source.kind != frontend::NodeKind::Name || program_.sharedReads.count(&source) != 0)
        return false;
    auto global = program_.valueReads.find(&source);
    if (global != program_.valueReads.end())
        return global->second->isConst && !global->second->inlined;
    const Binding *binding = findBinding(std::string(source.text));
    return binding != nullptr && binding->capture < 0 && !binding->cell &&
           !names(*node.children[1], source.text);
}

void HirEmitter::emitLock(const SyntaxNode &node) {
    pushScope();
    bool outer = state_.lockSetup;
    state_.lockSetup = true;
    const TypedProgram::MutexMethods &methods = program_.mutexMethods.at(&node);
    Ty mutexType = concrete(typeOf(*node.children[0]));
    Ty valueType = mutexType.parameters()[0];
    Ty optional = Ty::optionalOf(valueType);
    bool borrowed = canBorrowMutex(node);
    Val source = emitExpression(*node.children[0]);
    hir::Var *mutex = declareLocal(mutexType, "lock.mutex");
    builder_.markVariableArtificial(mutex);
    if (borrowed) {
        builder_.assignTo(builder_.optSome(hirType(mutexType), source.value), mutex);
    } else {
        storeIntoVariable(mutex, source, true);
        keepReference(mutex, mutexType);
    }
    locate(node);
    Val handle = readBinding({mutex, mutexType});
    hir::Value *locked =
        builder_.callRuntime(builder_.boolType(), "rt_mutex_lock",
                             {builder_.refBits(hirType(mutexType), handle.value),
                              builder_.constSigned(hirType(Ty::Long), borrowed ? 0 : 1)});
    hir::Block *fine = builder_.declareBlock(uniqueName("lock.held"));
    hir::Block *poisoned = builder_.declareBlock(uniqueName("lock.poisoned"));
    builder_.condBr(locked, fine, poisoned);
    startBlock(poisoned);
    emitPanic(node, 15); // PANIC_POISONED (src/runtime/rt.h)
    startBlock(fine);
    handle = readBinding({mutex, mutexType});
    hir::Var *variable = declareLocal(valueType, std::string(node.text));
    builder_.setVariableDebugName(variable, std::string(node.text));
    bool direct = !isReferenceTy(valueType) || isDirectSlot(valueType);
    if (direct) { // the variable holds the reference `get` gives; `unlock` takes it back
        hir::Value *bits =
            builder_.callRuntime(hirType(Ty::Long), "rt_mutex_get",
                                 {builder_.refBits(hirType(mutexType), handle.value)});
        storeIntoVariable(variable, fromSlot(valueType, bits), true);
    } else {
        hir::Value *stored = builder_.call(methodFunction(*methods.get, mutexType), {handle.value});
        hir::Var *content = declareLocal(optional, "lock.content");
        builder_.markVariableArtificial(content);
        storeIntoVariable(
            content, {stored, isReferenceTy(optional) ? Own::Owned : Own::Plain, optional}, true);
        keepReference(content, optional);
        hir::Value *item = optionalGet(optional, content);
        storeIntoVariable(variable,
                          {item, isReferenceTy(valueType) ? Own::Borrowed : Own::Plain, valueType},
                          true);
        keepReference(variable, valueType);
    }
    state_.scopes.back().names[std::string(node.text)] = {variable, valueType};
    state_.scopes.back().unlock = {mutex, mutexType, std::string(node.text), direct, !borrowed};
    if (borrowed)
        state_.scopes.back().unlock.borrowedFrom = std::string(node.children[0]->text);
    state_.lockSetup = outer;
    collectReadOnly(*node.children[1]);
    ++state_.lockDepth;
    emitBlock(*node.children[1], true); // its locals die before the unlock
    --state_.lockDepth;
    popScope();
}

// What goes back into the mutex at an exit of the lock block (`return`, `break`, the end).
hir::Value *HirEmitter::unlockValue(const Scope &scope) {
    if (scope.unlock.mutex == nullptr ||
        compilerMutation() == 206) // mutation 206: the lock is never released
        return nullptr;
    Val value = readBinding(scope.names.at(scope.unlock.name));
    if (scope.unlock.direct)
        value.own = Own::Owned;
    return ownSlot(value);
}

} // namespace saqut::compiler
