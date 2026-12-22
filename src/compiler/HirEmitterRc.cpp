// HIR generation: the reference-counting rules (issue #312, #333; docs/heavyir-ownership.md part
// b). Reference values are strings, arrays and structs (and opt of those). Every mutation hook
// below breaks exactly one rule on purpose (scripts/compiler_mutation.sh); the sqt tests must
// notice each of them.
#include "support/CompilerMutation.h"
#include "compiler/HirEmitter.h"

namespace saqut::compiler {

void HirEmitter::retainValue(const Val &value) {
    if (isReferenceTy(value.type))
        builder_.retain(hirType(value.type), value.value);
}

void HirEmitter::releaseValue(const Val &value) {
    if (isReferenceTy(value.type))
        builder_.release(hirType(value.type), value.value, value.stamp);
}

// An i64 $variable that starts at -1 (no epoch is ever -1, so an unwritten stamp never matches).
hir::Var *HirEmitter::newStamp() {
    hir::Type *longType = hirType(Ty::Long);
    hir::Var *stamp =
        builder_.declareVariable(longType, uniqueName("stamp"), builder_.constSigned(longType, -1));
    builder_.markVariableArtificial(stamp);
    return stamp;
}

hir::Var *HirEmitter::stampOf(hir::Var *local) {
    hir::Var *&stamp = state_.localStamps[local];
    if (stamp == nullptr)
        stamp = newStamp();
    return stamp;
}

// The local now holds an owned value, not a temporary borrow: its release must register candidates.
void HirEmitter::clearStamp(hir::Var *local) {
    hir::Type *longType = hirType(Ty::Long);
    builder_.assignTo(builder_.copy(longType, builder_.constSigned(longType, -1)), stampOf(local));
}

void HirEmitter::releaseIfOwned(const Val &value) {
    if (value.own == Own::Owned)
        releaseValue(value);
}

bool HirEmitter::isBoxed(Ty type) {
    return type.is(TyKind::Array) || type.is(TyKind::Struct) || type.is(TyKind::Weak);
}

Ty HirEmitter::slotTypeOf(Ty type) { return isBoxed(type) ? Ty::optionalOf(type) : type; }

// A $variable for a local of `type`; an array/struct local gets an opt<T> slot (see HirEmitter.h).
hir::Var *HirEmitter::declareLocal(Ty type, const std::string &name) {
    Ty slot = slotTypeOf(type);
    hir::Var *variable = builder_.declareVariable(hirType(slot), uniqueName(name), zeroValue(slot));
    if (isBoxed(type))
        state_.boxed.insert(variable);
    return variable;
}

// Reading a name: a %parameter or an unboxed $variable is used directly, a boxed one is unwrapped
// (the slot is never null once the name is in scope).
HirEmitter::Val HirEmitter::readBinding(const Binding &binding) {
    if (binding.cell) // also a captured one: the capture is the variable that holds the cell
        return readCell(binding);
    if (binding.capture >= 0)
        return readCapture(binding);
    Own own = isReferenceTy(binding.type) ? Own::Borrowed : Own::Plain;
    // K-111: the one use of a directly moved owned parameter takes its +1
    auto movable = state_.movableParameters.find(binding.value);
    if (movable != state_.movableParameters.end() && !movable->second.moved && own == Own::Borrowed) {
        if (compilerMutation() !=
            169) // mutation 169: the move is not recorded (the parameter is released again)
            movable->second.moved = true;
        return {binding.value, Own::Owned, binding.type};
    }
    auto *variable = binding.value->vkind == hir::ValueKind::Var
                         ? static_cast<hir::Var *>(binding.value)
                         : nullptr;
    if (variable != nullptr && state_.boxed.count(variable) != 0)
        return {builder_.optUnwrap(hirType(binding.type), variable), own, binding.type};
    return {binding.value, own, binding.type};
}

bool HirEmitter::outlivesSweep(Ty declared) {
    if (declared.is(TyKind::Optional))
        return outlivesSweep(declared.element());
    if (compilerMutation() == 236) // mutation 236: `shared` locals are not listed
        return isHandleTy(declared);
    return isHandleTy(declared) || declared.isShared();
}

Ty HirEmitter::declaredType(const frontend::SyntaxNode &node) const {
    return substitute(program_.types.at(&node), state_.bindings);
}

void HirEmitter::keepReference(hir::Var *variable, Ty type, Ty declared) {
    if (!isReferenceTy(type))
        return;
    state_.scopes.back().references.push_back({variable, slotTypeOf(type)});
    if (!state_.lockSetup && outlivesSweep(declared == Ty::Error ? type : declared))
        roots_.keep(variable);
}

// Rules 7, 8, 12: release the reference locals of scopes[fromDepth..], innermost scope and latest
// declaration first. Only locals that were already declared are in the lists, so a not-yet-declared
// slot is never released.
void HirEmitter::releaseScopes(size_t fromDepth) {
    for (size_t i = state_.scopes.size(); i-- > fromDepth;) {
        // a `lock` scope: its values are released while the lock is held; the mutex itself, when
        // the block holds a reference of it (the first of the scope), after the unlock
        const Scope &scope = state_.scopes[i];
        hir::Value *next = unlockValue(scope);
        const auto &references = scope.references;
        size_t after = next != nullptr && scope.unlock.ownsMutex ? 1 : 0;
        auto release = [&](const Local &local) {
            auto stamp = state_.localStamps.find(local.variable);
            builder_.release(hirType(local.slotType), local.variable,
                             stamp == state_.localStamps.end() ? nullptr : stamp->second);
        };
        for (size_t j = references.size(); j-- > after;)
            release(references[j]);
        if (next != nullptr)
            builder_.callRuntime(
                builder_.voidType(), "rt_mutex_unlock",
                {builder_.refBits(hirType(scope.unlock.type),
                                  readBinding({scope.unlock.mutex, scope.unlock.type}).value),
                 next});
        if (after == 1)
            release(references[0]);
    }
}

// Rules 1 and 2: a value borrowed out of an array element (or a field) is retained before a call
// that could change its owner; it becomes an owned temporary that its consumer releases.
HirEmitter::Val HirEmitter::retainIfFromContainer(Val value, int elementMutation,
                                                  int fieldMutation) {
    if (!value.fromContainer || value.own != Own::Borrowed || !isReferenceTy(value.type) ||
        compilerMutation() == (value.fromField ? fieldMutation : elementMutation))
        return value;
    hir::Var *stamp = newStamp();
    builder_.retain(hirType(value.type), value.value, stamp);
    value.stamp = stamp;
    value.own = Own::Owned;
    value.fromContainer = false;
    value.fromField = false;
    return value;
}

// A %temporary dies at the end of its block. Before control flow splits (`&&`, `||`) a temporary
// that is still needed afterwards moves into a hidden $variable; ownership travels with it. A boxed
// value is read back by the caller (emitOperands) once the split is over.
HirEmitter::Val HirEmitter::spill(const Val &value) {
    if (value.value == nullptr || value.value->vkind != hir::ValueKind::Inst)
        return value;
    Ty slot = slotTypeOf(value.type);
    hir::Var *variable =
        builder_.declareVariable(hirType(slot), uniqueName("spill"), zeroValue(slot));
    builder_.markVariableArtificial(variable);
    if (isBoxed(value.type)) {
        state_.boxed.insert(variable);
        builder_.assignTo(builder_.optSome(hirType(value.type), value.value), variable);
    } else {
        builder_.assignTo(builder_.copy(hirType(slot), value.value), variable);
    }
    return {variable, value.own, value.type, value.fromContainer};
}

// A hidden $variable holding a borrowed alias of `value` (the verifier only allows `copy` into a
// $variable). The alias carries no count of its own: it is released (or returned) exactly once.
hir::Var *HirEmitter::aliasOf(Ty type, hir::Value *value, const std::string &name) {
    hir::Var *alias = builder_.declareVariable(hirType(type), uniqueName(name), zeroValue(type));
    builder_.markVariableArtificial(alias);
    builder_.assignTo(builder_.copy(hirType(type), value), alias);
    return alias;
}

// Rule 6: a borrowed value must be retained before a variable keeps it. Rule 11: on assignment
// the order is "take the new value, store it, release the old one", so `x = x` stays correct.
// A declaration has no old value (the slot only holds the immortal placeholder or null).
void HirEmitter::storeIntoVariable(hir::Var *variable, Val value, bool isDeclaration) {
    bool boxed = state_.boxed.count(variable) != 0;
    Ty slot = boxed ? Ty::optionalOf(value.type) : value.type;
    auto write = [&]() {
        if (boxed)
            builder_.assignTo(builder_.optSome(hirType(value.type), value.value), variable);
        else
            builder_.assignTo(builder_.copy(hirType(slot), value.value), variable);
    };
    if (!isReferenceTy(value.type)) {
        write();
        return;
    }
    // K-109: a retain of a borrowed value is a temporary borrow; the local's release takes its
    // epoch stamp
    auto retainForLocal = [&]() {
        builder_.retain(hirType(value.type), value.value, stampOf(variable));
    };
    // an owned value that is itself a stamped temporary borrow (`let l : T = x else {...}`) passes
    // its stamp on
    auto adoptStamp = [&]() {
        hir::Type *longType = hirType(Ty::Long);
        builder_.assignTo(builder_.copy(longType, value.stamp), stampOf(variable));
    };
    if (isDeclaration) {
        if (value.own == Own::Borrowed && compilerMutation() != 1) // mutation 1
            retainForLocal();
        else if (value.own == Own::Owned && value.stamp != nullptr)
            adoptStamp();
        write();
        return;
    }
    if (compilerMutation() ==
        12) { // mutation 12: the old value is released before the new one is taken
        hir::Var *old = aliasOf(slot, variable, "old");
        releaseValue({old, Own::Owned, slot});
        if (value.own == Own::Borrowed)
            retainValue(value);
        write();
        return;
    }
    if (value.own == Own::Borrowed && compilerMutation() != 2) // mutation 2
        retainForLocal();
    else if (value.own == Own::Owned && value.stamp != nullptr)
        adoptStamp();
    else if (compilerMutation() != 165) // mutation 165: an owned value keeps the old stamp
        clearStamp(variable);
    hir::Var *old = aliasOf(slot, variable, "old"); // alias of the old value
    write();
    auto copy = state_.parameterCopies.find(variable);
    if (compilerMutation() == 14 && copy != state_.parameterCopies.end()) { // mutation 14
        // the caller's borrowed argument is released instead of the copy's old value
        releaseValue({copy->second, Own::Owned, value.type});
        return;
    }
    if (compilerMutation() != 3) // mutation 3: the old value leaks
        releaseValue({old, Own::Owned, slot});
}

// Parameters are borrowed (DECISIONS.md K-39): the caller owns them and the callee never releases
// them. A parameter that the body assigns to gets an owned local copy at entry instead (retain,
// rule 6); every use and assignment goes to the copy, which then follows the ordinary local rules
// (7, 8, 11, 12). Releasing the old value on assignment is then safe: the entry retain separated
// the copy's count from the caller's. Parameters that are never assigned stay borrowed and cost
// nothing.
void HirEmitter::bindParameter(const FunctionInfo &info, size_t index, hir::Value *parameter) {
    Ty type = concrete(info.parameters[index]);
    const std::string &name = info.parameterNames[index];
    // the parameter of a callback arrives with a reference of its own (K-125/4)
    bool received = info.isCallback && isReferenceTy(type);
    if (program_.boxedDeclarations.count(info.node->children[1]->children[index]) != 0) {
        Own own = received ? Own::Owned : isReferenceTy(type) ? Own::Borrowed : Own::Plain;
        state_.scopes.back().names[name] = makeCell(type, {parameter, own, type}, name);
        return;
    }
    if (static_cast<hir::Param *>(parameter)->owned) {
        bindOwnedParameter(info, index, static_cast<hir::Param *>(parameter));
        return;
    }
    if (received) {
        hir::Var *local = declareLocal(type, name);
        builder_.setVariableDebugName(local, name);
        storeIntoVariable(local, {parameter, Own::Owned, type}, true);
        state_.scopes.back().names[name] = {local, type};
        keepReference(local, type, substitute(info.parameters[index], state_.bindings));
        return;
    }
    if (!info.assignedParameters[index] && !info.capturedParameters[index]) {
        state_.scopes.back().names[name] = {parameter, type};
        return;
    }
    hir::Var *copy = declareLocal(type, name);
    builder_.setVariableDebugName(copy, name);
    Val value{parameter, isReferenceTy(type) ? Own::Borrowed : Own::Plain, type};
    if (compilerMutation() == 13) // mutation 13: the copy does not own its value
        value.own = Own::Owned;
    storeIntoVariable(copy, value, true);
    state_.scopes.back().names[name] = {copy, type};
    state_.parameterCopies[copy] = parameter;
    if (compilerMutation() != 15) // mutation 15: the copy is never released
        keepReference(copy, type, substitute(info.parameters[index], state_.bindings));
}

} // namespace saqut::compiler
