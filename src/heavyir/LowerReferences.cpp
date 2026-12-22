// stack references (the verifier keeps them inside their frame), layout prefixes and function
// tables (the same pointer; the table is in the desc), raw reference bits and weak boxes
#include "heavyir/LowerFamilies.h"

namespace saqut::hir::lowering {

void ReferenceLowering::variableReference(const Instruction &I) {
    values_.define(I, values_.slotAddress(static_cast<const Var *>(I.ops[0])));
}

void ReferenceLowering::referenceLoad(const Instruction &I) {
    const Type *T = I.aux;
    values_.define(I, b_.load(layout_.ty(T), op(I, 0)));
}

void ReferenceLowering::referenceStore(const Instruction &I) { b_.store(op(I, 1), op(I, 0)); }

void ReferenceLowering::bind(const Instruction &I) {
    const Type *T = I.aux;
    // the environment goes into a frame slot of its own; the result is { fn, &slot }
    auto *slot = b_.alloca_(layout_.ty(T->params[0]->elem), "env");
    b_.store(op(I, 1), slot);
    L::Value *bound = b_.insertValue(out_.constZero(layout_.ty(I.type)), op(I, 0), {0});
    values_.define(I, b_.insertValue(bound, slot, {1}));
}

void ReferenceLowering::view(const Instruction &I) { values_.define(I, op(I, 0)); }

void ReferenceLowering::referenceToBits(const Instruction &I) {
    values_.define(I, b_.ptrToInt(op(I, 0)));
}

void ReferenceLowering::bitsToReference(const Instruction &I) {
    values_.define(I, b_.intToPtr(op(I, 0)));
}

void ReferenceLowering::weakNew(const Instruction &I) {
    values_.define(I, b_.call(runtime_.rtWeakNew_, {op(I, 0)}));
}

void ReferenceLowering::weakGet(const Instruction &I) {
    values_.define(I, b_.call(runtime_.rtWeakGet_, {op(I, 0)}));
}

} // namespace saqut::hir::lowering
