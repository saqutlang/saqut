// HIR generation: `mutex<T>(v)` and `lock (m as x) { }` (DECISIONS.md K-120/6, K-121/13). The
// backend knows no locks: both are calls of the std class __Mutex (std/sync.sqt); every way out of
// the block runs `unlock`.
#include "compiler/CompilerMutation.h"
#include "compiler/HirEmitter.h"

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
    scopes_.back().unlock = {mutex, mutexType, std::string(node.text), methods.unlock};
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
    builder_.call(methodFunction(*scope.unlock.method, scope.unlock.type),
                  {handle.value, value.value});
}

} // namespace saqut::compiler
