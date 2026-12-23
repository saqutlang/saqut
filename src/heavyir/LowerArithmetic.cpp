// arithmetic, comparison, conversion, copy and select
#include "heavyir/LowerFamilies.h"
#include <vector>

namespace saqut::hir::lowering {

namespace {

L::Pred cmpPred(Op op, const Type *t) {
    if (t->isFloat()) {
        switch (op) {
        case Op::Eq:
            return L::Pred::OEQ;
        case Op::Lt:
            return L::Pred::OLT;
        case Op::Le:
            return L::Pred::OLE;
        case Op::Gt:
            return L::Pred::OGT;
        default:
            return L::Pred::OGE;
        }
    }
    // mutation 320: dec values are compared as unsigned
    bool s = (t->isInt() && t->isSigned) || (t->isDec() && compilerMutation() != 320);
    switch (op) {
    case Op::Eq:
        return L::Pred::EQ;
    case Op::Ne:
        return L::Pred::NE;
    case Op::Lt:
        return s ? L::Pred::SLT : L::Pred::ULT;
    case Op::Le:
        return s ? L::Pred::SLE : L::Pred::ULE;
    case Op::Gt:
        return s ? L::Pred::SGT : L::Pred::UGT;
    default:
        return s ? L::Pred::SGE : L::Pred::UGE;
    }
}

} // namespace

void ArithmeticLowering::addSubMul(const Instruction &I) {
    const Type *T = I.aux;
    if (T->isDec()) {
        values_.define(I, decimal_.binary(I.op, op(I, 0), op(I, 1)));
        return;
    }
    if (T->isFloat()) {
        L::Opcode fo = I.op == Op::Add   ? L::Opcode::FAdd
                       : I.op == Op::Sub ? L::Opcode::FSub
                                         : L::Opcode::FMul;
        values_.define(I, fo == L::Opcode::FAdd   ? b_.fadd(op(I, 0), op(I, 1))
                          : fo == L::Opcode::FSub ? b_.fsub(op(I, 0), op(I, 1))
                                                  : b_.fmul(op(I, 0), op(I, 1)));
        return;
    }
    if (!checksOverflow(opts_)) { // K-80: a release build wraps (no nsw/nuw, so defined)
        values_.define(I, I.op == Op::Add   ? b_.add(op(I, 0), op(I, 1))
                          : I.op == Op::Sub ? b_.sub(op(I, 0), op(I, 1))
                                            : b_.mul(op(I, 0), op(I, 1)));
        return;
    }
    checkedAddSubMul(I);
}

void ArithmeticLowering::divRem(const Instruction &I) {
    const Type *T = I.aux;
    bool div = I.op == Op::Div;
    if (T->isDec()) {
        values_.define(I, decimal_.binary(I.op, op(I, 0), op(I, 1)));
        return;
    }
    if (T->isFloat()) {
        values_.define(I, div ? b_.fdiv(op(I, 0), op(I, 1)) : b_.frem(op(I, 0), op(I, 1)));
        return;
    }
    auto *a = flow_.carry(op(I, 0)), *d = flow_.carry(op(I, 1));
    L::Type *lt = layout_.ty(T);
    flow_.check(b_.icmp(L::Pred::EQ, d, intConstOf(out_, lt, 0)), rt::PANIC_DIV_ZERO);
    if (T->isSigned)
        flow_.check(b_.and_(b_.icmp(L::Pred::EQ, a, intConstOf(out_, lt, tMin(T))),
                            b_.icmp(L::Pred::EQ, d, intConstOf(out_, lt, -1))),
                    rt::PANIC_DIV_ZERO);
    values_.define(I, T->isSigned ? (div ? b_.sdiv(a, d) : b_.srem(a, d))
                                  : (div ? b_.udiv(a, d) : b_.urem(a, d)));
}

void ArithmeticLowering::negate(const Instruction &I) {
    const Type *T = I.aux;
    if (T->isFloat()) {
        values_.define(I, b_.fneg(op(I, 0)));
        return;
    }
    if (T->isDec()) {
        values_.define(I, decimal_.negate(op(I, 0)));
        return;
    }
    if (!checksOverflow(opts_)) { // K-80: -MIN is MIN
        values_.define(I, b_.sub(intConstOf(out_, layout_.ty(T), 0), op(I, 0)));
        return;
    }
    auto *r = b_.intrinsic(L::Intrin::SSubOv, {intConstOf(out_, layout_.ty(T), 0), op(I, 0)});
    auto *v = flow_.carry(b_.extractValue(r, {0}));
    flow_.check(b_.extractValue(r, {1}), rt::PANIC_OVERFLOW);
    values_.define(I, v);
}

void ArithmeticLowering::addWrap(const Instruction &I) {
    values_.define(I, b_.add(op(I, 0), op(I, 1)));
}

void ArithmeticLowering::subWrap(const Instruction &I) {
    values_.define(I, b_.sub(op(I, 0), op(I, 1)));
}

void ArithmeticLowering::mulWrap(const Instruction &I) {
    values_.define(I, b_.mul(op(I, 0), op(I, 1)));
}

void ArithmeticLowering::bitAnd(const Instruction &I) {
    values_.define(I, b_.and_(op(I, 0), op(I, 1)));
}

void ArithmeticLowering::bitOr(const Instruction &I) {
    values_.define(I, b_.or_(op(I, 0), op(I, 1)));
}

void ArithmeticLowering::bitXor(const Instruction &I) {
    values_.define(I, b_.xor_(op(I, 0), op(I, 1)));
}

void ArithmeticLowering::bitNot(const Instruction &I) {
    const Type *T = I.aux;
    values_.define(
        I, b_.xor_(op(I, 0), T->isBool() ? b_.i1(true) : intConstOf(out_, layout_.ty(T), -1)));
}

void ArithmeticLowering::shift(const Instruction &I) {
    const Type *T = I.aux;
    auto *a = flow_.carry(op(I, 0)), *s = flow_.carry(op(I, 1));
    flow_.check(b_.icmp(L::Pred::UGE, s, intConstOf(out_, layout_.ty(T), T->bits)),
                rt::PANIC_SHIFT);
    values_.define(I,
                   I.op == Op::Shl ? b_.shl(a, s) : (T->isSigned ? b_.ashr(a, s) : b_.lshr(a, s)));
}

void ArithmeticLowering::compare(const Instruction &I) {
    const Type *T = I.aux;
    if (T->isFloat() && I.op == Op::Ne) // IEEE: NaN != x her zaman true
        values_.define(I, b_.xor_(b_.fcmp(L::Pred::OEQ, op(I, 0), op(I, 1)), b_.i1(true)));
    else if (T->isFloat())
        values_.define(I, b_.fcmp(cmpPred(I.op, T), op(I, 0), op(I, 1)));
    else
        values_.define(I, b_.icmp(cmpPred(I.op, T), op(I, 0), op(I, 1)));
}

void ArithmeticLowering::convert(const Instruction &I) {
    const Type *T = I.aux;
    if (T->isDec() || I.type->isDec())
        values_.define(I, decimal_.convert(T, I.type, op(I, 0)));
    else
        values_.define(I, conversions_.conv(T, I.type, op(I, 0)));
}

void ArithmeticLowering::convertWrapping(const Instruction &I) {
    const Type *T = I.aux;
    values_.define(I, conversions_.convWrap(T, I.type, op(I, 0)));
}

void ArithmeticLowering::copy(const Instruction &I) { values_.define(I, op(I, 0)); }

void ArithmeticLowering::select(const Instruction &I) {
    values_.define(I, b_.select(op(I, 0), op(I, 1), op(I, 2)));
}

// `--debug`: an overflow panics
void ArithmeticLowering::checkedAddSubMul(const Instruction &I) {
    const Type *T = I.aux;
    static const L::Intrin S[] = {L::Intrin::SAddOv, L::Intrin::SSubOv, L::Intrin::SMulOv};
    static const L::Intrin U[] = {L::Intrin::UAddOv, L::Intrin::USubOv, L::Intrin::UMulOv};
    int k = I.op == Op::Add ? 0 : I.op == Op::Sub ? 1 : 2;
    auto *r = b_.intrinsic(T->isSigned ? S[k] : U[k], {op(I, 0), op(I, 1)});
    auto *v = flow_.carry(b_.extractValue(r, {0}));
    flow_.check(b_.extractValue(r, {1}), rt::PANIC_OVERFLOW);
    values_.define(I, v);
}

} // namespace saqut::hir::lowering
