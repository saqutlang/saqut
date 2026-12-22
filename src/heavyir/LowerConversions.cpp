#include "heavyir/LowerConversions.h"
#include <cfloat>
#include <cmath>

namespace saqut::hir::lowering {

// Unchecked integer conversion: trunc when narrowing, sext/zext by the source's signedness when
// widening, the same bits at equal width. Never panics.
L::Value *Conversions::convWrap(const Type *S, const Type *D, L::Value *x) {
    if (D->bits == S->bits)
        return x;
    if (D->bits < S->bits)
        return b_.trunc(x, layout_.ty(D));
    return S->isSigned ? b_.sext(x, layout_.ty(D)) : b_.zext(x, layout_.ty(D));
}

L::Value *Conversions::conv(const Type *S, const Type *D, L::Value *x) {
    if (S == D)
        return x;
    if (S->isBool())
        return D->isFloat() ? b_.cast(L::Opcode::UIToFP, x, layout_.ty(D))
                            : b_.zext(x, layout_.ty(D));
    if (S->isInt() && D->isInt())
        return integerToInteger(S, D, x);
    if (S->isInt() && D->isFloat())
        return b_.cast(S->isSigned ? L::Opcode::SIToFP : L::Opcode::UIToFP, x, layout_.ty(D));
    if (S->isFloat() && D->isInt())
        return floatToInteger(S, D, x);
    if (S->isFloat() && D->isFloat())
        return floatToFloat(S, D, x);
    return x;
}

L::Value *Conversions::integerToInteger(const Type *S, const Type *D, L::Value *x) {
    x = flow_.carry(x);
    L::Type *st = layout_.ty(S);
    if (D->bits >= S->bits) {
        // widening (or equal width): only signed -> unsigned can be negative,
        // at equal width unsigned -> signed cannot have its top bit set
        if (S->isSigned && !D->isSigned)
            flow_.check(b_.icmp(L::Pred::SLT, x, intConstOf(out_, st, 0)), rt::PANIC_CONV);
        if (!S->isSigned && D->isSigned && D->bits == S->bits)
            flow_.check(b_.icmp(L::Pred::SLT, x, intConstOf(out_, st, 0)), rt::PANIC_CONV);
        if (D->bits == S->bits)
            return x;
        return S->isSigned ? b_.sext(x, layout_.ty(D)) : b_.zext(x, layout_.ty(D));
    }
    // narrowing: the value must be in range D
    __int128 lo = tMin(D), hi = tMax(D);
    if (S->isSigned) {
        flow_.check(b_.or_(b_.icmp(L::Pred::SLT, x, intConstOf(out_, st, lo)),
                           b_.icmp(L::Pred::SGT, x, intConstOf(out_, st, hi))),
                    rt::PANIC_CONV);
    } else {
        flow_.check(b_.icmp(L::Pred::UGT, x, intConstOf(out_, st, hi)), rt::PANIC_CONV);
    }
    return b_.trunc(x, layout_.ty(D));
}

L::Value *Conversions::floatToInteger(const Type *S, const Type *D, L::Value *x) {
    // NaN comparisons return false -> panic
    x = flow_.carry(x);
    double lo = (double)tMin(D),
           hiEx = D->isSigned ? std::ldexp(1.0, (int)D->bits - 1) : std::ldexp(1.0, (int)D->bits);
    auto *fl = out_.constFloat(layout_.ty(S), lo), *fh = out_.constFloat(layout_.ty(S), hiEx);
    auto *ok = b_.and_(b_.fcmp(L::Pred::OGE, x, fl), b_.fcmp(L::Pred::OLT, x, fh));
    flow_.check(b_.xor_(ok, b_.i1(true)), rt::PANIC_CONV);
    return b_.cast(D->isSigned ? L::Opcode::FPToSI : L::Opcode::FPToUI, x, layout_.ty(D));
}

L::Value *Conversions::floatToFloat(const Type *S, const Type *D, L::Value *x) {
    if (D->bits > S->bits)
        return b_.cast(L::Opcode::FPExt, x, layout_.ty(D));
    // f64 -> f32: a finite value must fit in f32 (inf/nan pass through as they are)
    x = flow_.carry(x);
    auto *ax = b_.intrinsic(L::Intrin::FAbs, {x});
    auto *big = b_.fcmp(L::Pred::OGT, ax, out_.constFloat(layout_.ty(S), (double)FLT_MAX));
    auto *fin = b_.fcmp(L::Pred::ONE, ax, out_.constFloat(layout_.ty(S), __builtin_inf()));
    flow_.check(b_.and_(big, fin), rt::PANIC_CONV);
    return b_.cast(L::Opcode::FPTrunc, x, layout_.ty(D));
}

} // namespace saqut::hir::lowering
