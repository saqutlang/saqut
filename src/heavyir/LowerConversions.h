// Conversions between number types, with their range checks.
#pragma once

#include "heavyir/LowerFlow.h"

namespace saqut::hir::lowering {

// integer bounds of type T
inline __int128 tMin(const Type *t) { return t->isSigned ? -((__int128)1 << (t->bits - 1)) : 0; }
inline __int128 tMax(const Type *t) {
    return t->isSigned ? ((__int128)1 << (t->bits - 1)) - 1 : ((__int128)1 << t->bits) - 1;
}

// integer constant of the LightIR type `in`
inline L::Value *intConstOf(L::Module &out, L::Type *in, __int128 v) {
    return out.constInt(in, (L::u128)v);
}

class Conversions {
  public:
    Conversions(const LowerContext &context, TypeLayout &layout, BlockFlow &flow)
        : out_(context.out), b_(context.builder), layout_(layout), flow_(flow) {}

    // Unchecked integer conversion: trunc when narrowing, sext/zext by the source's signedness when
    // widening, the same bits at equal width. Never panics.
    L::Value *convWrap(const Type *S, const Type *D, L::Value *x);
    // checked: a value that does not fit panics
    L::Value *conv(const Type *S, const Type *D, L::Value *x);

  private:
    L::Value *integerToInteger(const Type *S, const Type *D, L::Value *x);
    L::Value *floatToInteger(const Type *S, const Type *D, L::Value *x);
    L::Value *floatToFloat(const Type *S, const Type *D, L::Value *x);

    L::Module &out_;
    L::Builder &b_;
    TypeLayout &layout_;
    BlockFlow &flow_;
};

} // namespace saqut::hir::lowering
