// RC instructions and late initialization
#include "heavyir/LowerFamilies.h"

namespace saqut::hir::lowering {

void CounterLowering::retain(const Instruction &I) {
    const Type *T = I.aux;
    counters_.retain(T, op(I, 0));
    if (I.ops.size() == 2)
        values_.writeVar(static_cast<const Var *>(I.ops[1]), isolate_.epoch());
}

void CounterLowering::release(const Instruction &I) {
    const Type *T = I.aux;
    const Var *stamp = I.ops.size() == 2 ? static_cast<const Var *>(I.ops[1]) : nullptr;
    counters_.release(T, op(I, 0), stamp);
}

void CounterLowering::init(const Instruction &I) {
    values_.writeVar(static_cast<Var *>(I.ops[0]), op(I, 1));
}

} // namespace saqut::hir::lowering
