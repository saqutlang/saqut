// decimal: all inline, no runtime call
#include "backend/LoweringFamilies.h"
#include <llvm/IR/Constants.h>

namespace saqut::backend::lowering {

using namespace saqut::lir;

// x / d (unsigned, d constant), Granlund-Montgomery: q = (x * M) >> (N + l)
//   N: the maximum number of bits of x, l = ceil(log2 d), M = ceil(2^(N+l) / d)
// Without a division instruction or a library call, only a multiplication + shift.
llvm::Value *DecimalLowering::udivConst(llvm::Value *x, const llvm::APInt &dIn, unsigned N) {
    auto *t = x->getType();
    unsigned l = dIn.ceilLogBase2();
    unsigned W = ((2 * N + l + 1) + 63) / 64 * 64;
    llvm::APInt d = dIn.zext(W);
    llvm::APInt pow = llvm::APInt::getOneBitSet(W, N + l);
    llvm::APInt M = pow.udiv(d);
    if (!(M * d == pow))
        M += 1;
    auto *wt = llvm::IntegerType::get(ctx_, W);
    auto *p = b_.CreateMul(b_.CreateZExt(x, wt), llvm::ConstantInt::get(wt, M), "", true, false);
    return b_.CreateTrunc(b_.CreateLShr(p, N + l), t);
}

// Signed constant division rounding toward zero (sdiv semantics); branch-free.
llvm::Value *DecimalLowering::sdivConst(llvm::Value *x, const llvm::APInt &d, unsigned N,
                                        const std::string &n) {
    auto *zero = llvm::ConstantInt::get(x->getType(), 0);
    auto *neg = b_.CreateICmpSLT(x, zero);
    auto *ax = b_.CreateSelect(neg, b_.CreateSub(zero, x), x);
    auto *q = udivConst(ax, d, N);
    return b_.CreateSelect(neg, b_.CreateSub(zero, q), q, n);
}

llvm::Constant *DecimalLowering::decOne(llvm::Type *t) {
    return llvm::ConstantInt::get(t, (uint64_t)DEC_ONE);
}

llvm::Value *DecimalLowering::add(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateAdd(op(I, 0), op(I, 1), n);
}

llvm::Value *DecimalLowering::subtract(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateSub(op(I, 0), op(I, 1), n);
}

llvm::Value *DecimalLowering::negate(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateNeg(op(I, 0), n);
}

// (a * b) / 10^18; the i256 intermediate cannot overflow: |a * b| <= 2^254
llvm::Value *DecimalLowering::wideProduct(const Instruction &I) {
    auto *a = b_.CreateSExt(op(I, 0), types_.i256());
    auto *c = b_.CreateSExt(op(I, 1), types_.i256());
    auto *p = b_.CreateMul(a, c, "", false, true);
    return sdivConst(p, llvm::APInt(256, (uint64_t)DEC_ONE), 255);
}

// (a * 10^18) / b; |a * 10^18| < 2^187
llvm::Value *DecimalLowering::wideQuotient(const Instruction &I) {
    auto *a = b_.CreateMul(b_.CreateSExt(op(I, 0), types_.i256()), decOne(types_.i256()), "", false,
                           true);
    return b_.CreateSDiv(a, b_.CreateSExt(op(I, 1), types_.i256()));
}

// The unchecked forms keep the low 128 bits of a result that does not fit
llvm::Value *DecimalLowering::multiply(const Instruction &I) {
    return b_.CreateTrunc(wideProduct(I), types_.ty(I.type), I.name);
}

llvm::Value *DecimalLowering::divide(const Instruction &I) {
    return b_.CreateTrunc(wideQuotient(I), types_.ty(I.type), I.name);
}

llvm::Value *DecimalLowering::withFits(llvm::Value *wide, const Instruction &I) {
    auto *result = llvm::cast<llvm::StructType>(types_.ty(I.type));
    auto *low = b_.CreateTrunc(wide, result->getElementType(0));
    auto *lost = b_.CreateICmpNE(wide, b_.CreateSExt(low, wide->getType()));
    auto *pair = b_.CreateInsertValue(llvm::PoisonValue::get(result), low, {0});
    return b_.CreateInsertValue(pair, lost, {1}, I.name);
}

llvm::Value *DecimalLowering::multiplyChecked(const Instruction &I) {
    return withFits(wideProduct(I), I);
}

llvm::Value *DecimalLowering::divideChecked(const Instruction &I) {
    return withFits(wideQuotient(I), I);
}

// The operand is signed. From 64 bits or less the result always fits (nsw); from i128 it may
// wrap, so the flag is not set.
llvm::Value *DecimalLowering::fromInteger(const Instruction &I) {
    unsigned bits = I.ops[0]->type->bits;
    auto *w = bits < 128 ? b_.CreateSExt(op(I, 0), types_.ty(I.type)) : op(I, 0);
    return b_.CreateMul(w, decOne(types_.ty(I.type)), I.name, false, bits <= 64);
}

llvm::Value *DecimalLowering::toInteger(const Instruction &I) {
    const std::string &n = I.name;
    auto *q = sdivConst(op(I, 0), llvm::APInt(128, (uint64_t)DEC_ONE), 128);
    return I.type->bits < 128 ? b_.CreateTrunc(q, types_.ty(I.type), n) : q;
}

} // namespace saqut::backend::lowering
