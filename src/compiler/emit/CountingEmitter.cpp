// CountingEmitter: see CountingEmitter.h.
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

void CountingEmitter::retainValue(const Val &value) {
    if (isReferenceTy(value.type))
        builder_.retain(types_.hirType(value.type), value.value);
}

void CountingEmitter::releaseValue(const Val &value) {
    if (isReferenceTy(value.type))
        builder_.release(types_.hirType(value.type), value.value, value.stamp);
}

// An i64 $variable that starts at -1 (no epoch is ever -1, so an unwritten stamp never matches).
hir::Var *CountingEmitter::newStamp() {
    hir::Type *longType = types_.hirType(Ty::Long);
    hir::Var *stamp = builder_.declareVariable(longType, context_.uniqueName("stamp"),
                                               builder_.constSigned(longType, -1));
    builder_.markVariableArtificial(stamp);
    return stamp;
}

hir::Var *CountingEmitter::stampOf(hir::Var *local) {
    hir::Var *&stamp = state_.localStamps[local];
    if (stamp == nullptr)
        stamp = newStamp();
    return stamp;
}

// The local now holds an owned value, not a temporary borrow: its release must register candidates.
void CountingEmitter::clearStamp(hir::Var *local) {
    hir::Type *longType = types_.hirType(Ty::Long);
    builder_.assignTo(builder_.copy(longType, builder_.constSigned(longType, -1)), stampOf(local));
}

void CountingEmitter::releaseIfOwned(const Val &value) {
    if (value.own == Own::Owned)
        releaseValue(value);
}

// Rules 1 and 2: a value borrowed out of an array element (or a field) is retained before a call
// that could change its owner; it becomes an owned temporary that its consumer releases.
Val CountingEmitter::retainIfFromContainer(Val value, int elementMutation, int fieldMutation) {
    if (!value.fromContainer || value.own != Own::Borrowed || !isReferenceTy(value.type) ||
        compilerMutation() == (value.fromField ? fieldMutation : elementMutation))
        return value;
    hir::Var *stamp = newStamp();
    hir::Value *reference = value.value;
    // already waiting in its boxed spill slot (a splitting operand came first)
    if (reference->vkind == hir::ValueKind::Var &&
        state_.boxed.count(static_cast<hir::Var *>(reference)) != 0)
        reference = builder_.optUnwrap(types_.hirType(value.type), reference);
    builder_.retain(types_.hirType(value.type), reference, stamp);
    value.stamp = stamp;
    value.own = Own::Owned;
    value.fromContainer = false;
    value.fromField = false;
    return value;
}

// Operands are read left to right: what a later operand's block may assign is taken now. A
// $variable operand would be read only at its use; a borrowed value could lose its owner.
Val CountingEmitter::keepAsRead(Val value) {
    if (value.value == nullptr || value.own == Own::Owned)
        return value;
    if (value.value->vkind == hir::ValueKind::Var &&
        state_.boxed.count(static_cast<hir::Var *>(value.value)) == 0 &&
        compilerMutation() != 893) // mutation 893: a variable is read at its use
        value.value = aliasOf(value.type, value.value, "earlier");
    if (value.own == Own::Borrowed && compilerMutation() != 892) { // mutation 892: no retain
        value.fromContainer = true;
        value = retainIfFromContainer(value, -1, -1);
    }
    return value;
}

// A %temporary dies at the end of its block. Before control flow splits (`&&`, `||`) a temporary
// that is still needed afterwards moves into a hidden $variable; ownership travels with it. A boxed
// value is read back by the caller (emitOperands) once the split is over.
Val CountingEmitter::spill(const Val &value) {
    if (value.value == nullptr || value.value->vkind != hir::ValueKind::Inst)
        return value;
    return {keepInVariable(value), value.own, value.type, value.fromContainer};
}

// Also for a %parameter. An array/struct goes into a boxed slot: it has no zero value of its own.
hir::Var *CountingEmitter::keepInVariable(const Val &value) {
    Ty slot = slotTypeOf(value.type);
    hir::Var *variable = builder_.declareVariable(
        types_.hirType(slot), context_.uniqueName("spill"), types_.zeroValue(slot));
    builder_.markVariableArtificial(variable);
    if (isBoxed(value.type)) {
        state_.boxed.insert(variable);
        builder_.assignTo(builder_.optSome(types_.hirType(value.type), value.value), variable);
    } else {
        builder_.assignTo(builder_.copy(types_.hirType(slot), value.value), variable);
    }
    return variable;
}

// A hidden $variable holding a borrowed alias of `value` (the verifier only allows `copy` into a
// $variable). The alias carries no count of its own: it is released (or returned) exactly once.
hir::Var *CountingEmitter::aliasOf(Ty type, hir::Value *value, const std::string &name) {
    hir::Var *alias = builder_.declareVariable(types_.hirType(type), context_.uniqueName(name),
                                               types_.zeroValue(type));
    builder_.markVariableArtificial(alias);
    builder_.assignTo(builder_.copy(types_.hirType(type), value), alias);
    return alias;
}

Val CountingEmitter::makeOwned(Val value) {
    if (value.own == Own::Borrowed && isReferenceTy(value.type)) {
        retainValue(value);
        value.own = Own::Owned;
    }
    value.fromContainer = false;
    return value;
}

// Stores the present value of `x ?? y` / `x else {}` into its result slot: a borrowed one is
// retained under the slot's epoch stamp (K-109), an owned one clears the stamp.
void CountingEmitter::storeSlotBorrow(hir::Var *slot, const Val &value) {
    if (value.own == Own::Borrowed && isReferenceTy(value.type)) {
        builder_.retain(types_.hirType(value.type), value.value, stampOf(slot));
        Val owned = value;
        owned.own = Own::Owned;
        owned.fromContainer = false;
        storeRaw(slot, owned);
        return;
    }
    if (isReferenceTy(value.type))
        clearStamp(slot);
    storeRaw(slot, makeOwned(value));
}

// Writes an owned value into a result slot without releasing what was there: the previous value
// already moved out to its consumer.
void CountingEmitter::storeRaw(hir::Var *slot, const Val &value) {
    if (state_.boxed.count(slot) != 0)
        builder_.assignTo(builder_.optSome(types_.hirType(value.type), value.value), slot);
    else
        builder_.assignTo(builder_.copy(types_.hirType(value.type), value.value), slot);
}

Val CountingEmitter::readSlot(hir::Var *slot, Ty type) {
    hir::Value *value = slot;
    if (state_.boxed.count(slot) != 0)
        value = builder_.optUnwrap(types_.hirType(type), slot);
    return {value, isReferenceTy(type) ? Own::Owned : Own::Plain, type};
}

} // namespace saqut::compiler::emit
