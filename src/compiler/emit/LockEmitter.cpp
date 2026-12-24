// LockEmitter: see LockEmitter.h.
#include "compiler/emit/LockEmitter.h"
#include "compiler/emit/CallSiteEmitter.h"
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/FunctionDeclarations.h"
#include "compiler/emit/HandleEmitter.h"
#include "compiler/emit/LocalEmitter.h"
#include "compiler/emit/LockGuardEmitter.h"
#include "compiler/emit/OptionalEmitter.h"
#include "compiler/emit/PendingValues.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/StatementEmitter.h"
#include "compiler/emit/TransferEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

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

// The empty mutex object exists; the value crosses into it like a `send`, and its reference is the
// mutex's from here on.
void LockEmitter::storeInNewMutex(const SyntaxNode &node, Val &mutex) {
    const SyntaxNode &argument = *node.children[1];
    Ty mutexType = context_.concrete(mutex.type);
    bool splits = expressions_.mayBranch(argument); // the new handle then waits in a $variable
    Val handle = splits ? counting_.spill(mutex) : mutex;
    Val value;
    {
        PendingValues pending(state_, counting_);
        if (mayLeaveEarly(argument) && compilerMutation() != 888) // mutation 888: the mutex leaks
            pending.hold(handle);
        value = expressions_.emitExpression(argument);
    }
    if (splits)
        handle.value = builder_.optUnwrap(types_.hirType(mutexType), handle.value);
    context_.locate(node);
    transfers_.holdOperand(argument, value);
    transfers_.releaseDeadLocals(node, {&argument});
    context_.locate(node);
    bool shared = transfers_.isShareTransfer(argument);
    if (shared)
        transfers_.emitTransferCheck(argument, value);
    const Val moved = value;
    value = conversions_.convertTo(value, mutexType.parameters()[0]);
    hir::Value *bits = lockGuard_.ownSlot(value);
    transfers_.emptyMovedLocal(argument);
    if (!shared)
        transfers_.emitTransferCheck(argument, moved);
    builder_.callRuntime(builder_.voidType(), "rt_mutex_unlock",
                         {builder_.refBits(types_.hirType(mutexType), handle.value), bits});
    mutex.value = handle.value;
}

// A value the slot of the mutex holds as it is, not in a box of its own.
bool LockEmitter::isDirectSlot(Ty type) {
    type = context_.concrete(type);
    return type == Ty::String || isHandleTy(type) || type.is(TyKind::Array) ||
           type.is(TyKind::Struct) || (type.is(TyKind::Optional) && isNativeOptional(type));
}

// `lock (m as x)` where `m` is a `const` global, or a local or parameter the block never mentions:
// nothing can take its reference away, so the block needs none of its own (and no atomic retain and
// release).
bool LockEmitter::canBorrowMutex(const SyntaxNode &node) {
    const SyntaxNode &source = *node.children[0];
    if (source.kind != frontend::NodeKind::Name || program_.sharedReads.count(&source) != 0)
        return false;
    auto global = program_.valueReads.find(&source);
    if (global != program_.valueReads.end())
        return global->second->isConst && !global->second->inlined;
    const Binding *binding = scopes_.findBinding(std::string(source.text));
    return binding != nullptr && binding->capture < 0 && !binding->cell &&
           !names(*node.children[1], source.text);
}

void LockEmitter::emitLock(const SyntaxNode &node) {
    scopes_.pushScope();
    bool outer = state_.lockSetup;
    state_.lockSetup = true;
    const TypedProgram::MutexMethods &methods = program_.mutexMethods.at(&node);
    Ty mutexType = context_.concrete(context_.typeOf(*node.children[0]));
    Ty valueType = mutexType.parameters()[0];
    bool borrowed = canBorrowMutex(node);
    Val source = expressions_.emitExpression(*node.children[0]);
    hir::Var *mutex = locals_.declareLocal(mutexType, "lock.mutex");
    builder_.markVariableArtificial(mutex);
    if (borrowed) {
        builder_.assignTo(builder_.optSome(types_.hirType(mutexType), source.value), mutex);
    } else {
        locals_.storeIntoVariable(mutex, source, true);
        locals_.keepReference(mutex, mutexType);
    }
    Val handle = acquire(node, mutex, mutexType, borrowed);
    hir::Var *variable = locals_.declareLocal(valueType, std::string(node.text));
    builder_.setVariableDebugName(variable, std::string(node.text));
    bool direct = !isReferenceTy(valueType) || isDirectSlot(valueType);
    bindValue(methods, variable, handle, mutexType, direct);
    state_.scopes.back().names[std::string(node.text)] = {variable, valueType};
    state_.scopes.back().unlock = {mutex, mutexType, std::string(node.text), direct, !borrowed};
    if (borrowed)
        state_.scopes.back().unlock.borrowedFrom = std::string(node.children[0]->text);
    state_.lockSetup = outer;
    lockGuard_.collectReadOnly(*node.children[1]);
    ++state_.lockDepth;
    statements_.emitBlock(*node.children[1], true); // its locals die before the unlock
    --state_.lockDepth;
    scopes_.popScope();
}

// Takes the lock (a poisoned mutex panics) and returns the handle.
Val LockEmitter::acquire(const SyntaxNode &node, hir::Var *mutex, Ty mutexType, bool borrowed) {
    context_.locate(node);
    Val handle = scopes_.readBinding({mutex, mutexType});
    hir::Value *locked =
        builder_.callRuntime(builder_.boolType(), "rt_mutex_lock",
                             {builder_.refBits(types_.hirType(mutexType), handle.value),
                              builder_.constSigned(types_.hirType(Ty::Long), borrowed ? 0 : 1)});
    hir::Block *fine = builder_.declareBlock(context_.uniqueName("lock.held"));
    hir::Block *poisoned = builder_.declareBlock(context_.uniqueName("lock.poisoned"));
    builder_.condBr(locked, fine, poisoned);
    flow_.startBlock(poisoned);
    callSites_.emitPanic(node, 15); // PANIC_POISONED (src/runtime/rt.h)
    flow_.startBlock(fine);
    handle = scopes_.readBinding({mutex, mutexType});
    return handle;
}

// The `as` name of the block: the protected value itself, or what `get` gives.
void LockEmitter::bindValue(const TypedProgram::MutexMethods &methods, hir::Var *variable,
                            const Val &handle, Ty mutexType, bool direct) {
    Ty valueType = mutexType.parameters()[0];
    Ty optional = Ty::optionalOf(valueType);
    if (direct) { // the variable holds the reference `get` gives; `unlock` takes it back
        hir::Value *bits =
            builder_.callRuntime(types_.hirType(Ty::Long), "rt_mutex_get",
                                 {builder_.refBits(types_.hirType(mutexType), handle.value)});
        locals_.storeIntoVariable(variable, handles_.fromSlot(valueType, bits), true);
    } else {
        hir::Value *stored =
            builder_.call(functions_.methodFunction(*methods.get, mutexType), {handle.value});
        hir::Var *content = locals_.declareLocal(optional, "lock.content");
        builder_.markVariableArtificial(content);
        locals_.storeIntoVariable(
            content, {stored, isReferenceTy(optional) ? Own::Owned : Own::Plain, optional}, true);
        locals_.keepReference(content, optional);
        hir::Value *item = optionals_.optionalGet(optional, content);
        locals_.storeIntoVariable(
            variable, {item, isReferenceTy(valueType) ? Own::Borrowed : Own::Plain, valueType},
            true);
        locals_.keepReference(variable, valueType);
    }
}

// What goes back into the mutex at an exit of the lock block (`return`, `break`, the end).
hir::Value *LockEmitter::unlockValue(const Scope &scope) {
    if (scope.unlock.mutex == nullptr ||
        compilerMutation() == 206) // mutation 206: the lock is never released
        return nullptr;
    Val value = scopes_.readBinding(scope.names.at(scope.unlock.name));
    if (scope.unlock.direct)
        value.own = Own::Owned;
    return lockGuard_.ownSlot(value);
}

} // namespace saqut::compiler::emit
