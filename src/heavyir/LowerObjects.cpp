// struct / obj (NEVER a call: compile-time layout), module-level variables (no check, no RC: the
// frontend orders and releases) and opt (null only here)
#include "heavyir/LowerFamilies.h"
#include "runtime/rt.h"

namespace saqut::hir::lowering {

void ObjectLowering::structNew(const Instruction &I) {
    const Type *T = I.aux;
    L::Value *s = out_.constZero(layout_.ty(T));
    for (size_t k = 0; k < I.ops.size(); ++k)
        s = b_.insertValue(s, op(I, k), {(unsigned)I.fieldOrder[k]});
    values_.define(I, s);
}

void ObjectLowering::objNew(const Instruction &I) {
    const Type *T = I.aux;
    auto *lay = layout_.objLayout(T->def);
    auto *p = b_.call(runtime_.rtNew_,
                      {descriptors_.desc(T), out_.sizeOf(lay)}); // rc = 1 (owned), desc written
    for (size_t k = 0; k < I.ops.size(); ++k)
        b_.store(op(I, k), fieldPtr(T->def, p, I.fieldOrder[k]));
    values_.define(I, p);
}

void ObjectLowering::fieldGet(const Instruction &I) {
    const Type *T = I.aux;
    if (T->isStruct())
        values_.define(I, b_.extractValue(op(I, 0), {(unsigned)I.field}));
    else
        values_.define(I, b_.load(layout_.ty(I.type), fieldPtr(T->def, op(I, 0), I.field)));
}

void ObjectLowering::fieldSet(const Instruction &I) {
    const Type *T = I.aux;
    if (T->isStruct()) {
        auto *var = static_cast<const Var *>(I.ops[0]);
        values_.writeVar(var, b_.insertValue(values_.val(var), op(I, 1), {(unsigned)I.field}));
    } else
        b_.store(op(I, 1), fieldPtr(T->def, op(I, 0), I.field));
}

void ObjectLowering::globalLoad(const Instruction &I) {
    values_.define(I, b_.load(layout_.ty(I.type), isolate_.globalAddress(I.global), "",
                              L::Ordering::NotAtomic, L::MemoryClass::IsolateGlobal));
}

void ObjectLowering::globalStore(const Instruction &I) {
    b_.store(op(I, 0), isolate_.globalAddress(I.global), L::Ordering::NotAtomic,
             L::MemoryClass::IsolateGlobal);
}

void ObjectLowering::optNone(const Instruction &I) { values_.define(I, b_.null()); }

void ObjectLowering::optSome(const Instruction &I) { values_.define(I, op(I, 0)); }

void ObjectLowering::optIs(const Instruction &I) {
    values_.define(I, b_.icmp(L::Pred::NE, op(I, 0), b_.null()));
}

void ObjectLowering::optUnwrap(const Instruction &I) {
    auto *x = flow_.carry(op(I, 0));
    flow_.check(b_.icmp(L::Pred::EQ, x, b_.null()), rt::PANIC_UNWRAP);
    values_.define(I, x);
}

} // namespace saqut::hir::lowering
