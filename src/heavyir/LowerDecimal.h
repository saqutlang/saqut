// `dec` arithmetic and conversions in HeavyIR lowering, with their checks (docs/heavyir-lowering.md
// "dec"). Overflow and division by zero panic in every build mode (DECISIONS.md K-138).
#pragma once

#include "heavyir/LowerFlow.h"

namespace saqut::hir::lowering {

class DecimalLowering {
  public:
    DecimalLowering(const LowerContext &context, BlockFlow &flow)
        : out_(context.out), b_(context.builder), lt_(context.types), flow_(flow) {}

    // Add, Sub, Mul, Div, Rem
    L::Value *binary(Op op, L::Value *a, L::Value *b);
    L::Value *negate(L::Value *a);
    // S or D is dec (the other side: an integer or f64)
    L::Value *convert(const Type *S, const Type *D, L::Value *x);

  private:
    L::Value *checkedResult(L::Value *pair, int disabledBy);
    L::Value *divide(L::Value *a, L::Value *b);
    L::Value *remainder(L::Value *a, L::Value *b);
    void checkDivisor(L::Value *divisor);
    L::Value *fromInteger(const Type *S, L::Value *x);
    L::Value *fromDouble(L::Value *x);
    L::Value *toInteger(const Type *D, L::Value *x);
    L::Value *toDouble(L::Value *x);

    L::Module &out_;
    L::Builder &b_;
    L::TypeContext &lt_;
    BlockFlow &flow_;
};

} // namespace saqut::hir::lowering
