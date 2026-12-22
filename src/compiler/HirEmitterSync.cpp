// HIR generation: `mutex<T>(v)` and `lock (m as x) { }` (DECISIONS.md K-120/6, K-121/13). The
// backend knows no locks: both are calls of the std class __Mutex (std/sync.sqt); every way out of
// the block runs `unlock`.
#include "compiler/CompilerMutation.h"
#include "compiler/HirEmitter.h"

namespace saqut::compiler {

using frontend::SyntaxNode;

// The empty mutex object exists; the value crosses into it like a `send`, and its reference is the
// mutex's from here on.
void HirEmitter::storeInNewMutex(const SyntaxNode &node, const Val &mutex) {
    const SyntaxNode &argument = *node.children[1];
    Ty mutexType = concrete(mutex.type);
    Val value = emitExpression(argument);
    locate(node);
    holdOperand(argument, value);
    releaseDeadLocals(node, {&argument});
    locate(node);
    emitTransferCheck(argument, value);
    value = convertTo(value, mutexType.parameters()[0]);
    hir::Value *bits = toSlot(value);
    builder_.callRuntime(builder_.voidType(), "rt_mutex_unlock",
                         {builder_.refBits(hirType(mutexType), mutex.value), bits});
    emptyMovedLocal(argument);
}

// A value the slot of the mutex holds as it is, not in a box of its own.
bool HirEmitter::isDirectSlot(Ty type) {
    type = concrete(type);
    return type == Ty::String || isHandleTy(type) || type.is(TyKind::Array) ||
           type.is(TyKind::Struct) || (type.is(TyKind::Optional) && isNativeOptional(type));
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
    hir::Var *variable = declareLocal(valueType, std::string(node.text));
    builder_.setVariableDebugName(variable, std::string(node.text));
    bool direct = isDirectSlot(valueType);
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
    scopes_.back().names[std::string(node.text)] = {variable, valueType};
    scopes_.back().unlock = {mutex, mutexType, std::string(node.text), direct};
    collectReadOnly(*node.children[1]);
    ++lockDepth_;
    emitBlock(*node.children[1], true); // its locals die before the unlock
    --lockDepth_;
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
    return toSlot(value);
}

} // namespace saqut::compiler
