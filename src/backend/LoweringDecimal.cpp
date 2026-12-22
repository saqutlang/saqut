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

llvm::Value *DecimalLowering::multiply(const Instruction &I) {
    const std::string &n = I.name;
    // (a * b) / 10^18  (i256 so the intermediate result does not overflow)
    auto *a = b_.CreateSExt(op(I, 0), types_.i256());
    auto *c = b_.CreateSExt(op(I, 1), types_.i256());
    auto *p = b_.CreateMul(a, c, "", false, true); // |p| < 2^254
    auto *q = sdivConst(p, llvm::APInt(256, (uint64_t)DEC_ONE), 255);
    return b_.CreateTrunc(q, types_.ty(I.type), n);
}

llvm::Value *DecimalLowering::divide(const Instruction &I) {
    const std::string &n = I.name;
    // (a * 10^18) / b
    auto *a = b_.CreateMul(b_.CreateSExt(op(I, 0), types_.i256()), decOne(types_.i256()), "", false,
                           true);
    auto *q = b_.CreateSDiv(a, b_.CreateSExt(op(I, 1), types_.i256()));
    return b_.CreateTrunc(q, types_.ty(I.type), n);
}

llvm::Value *DecimalLowering::fromInteger(const Instruction &I) {
    const std::string &n = I.name;
    auto *w = I.ops[0]->type->bits < 128 ? b_.CreateSExt(op(I, 0), types_.ty(I.type)) : op(I, 0);
    return b_.CreateMul(w, decOne(types_.ty(I.type)), n, false, true);
}

llvm::Value *DecimalLowering::toInteger(const Instruction &I) {
    const std::string &n = I.name;
    auto *q = sdivConst(op(I, 0), llvm::APInt(128, (uint64_t)DEC_ONE), 128);
    return I.type->bits < 128 ? b_.CreateTrunc(q, types_.ty(I.type), n) : q;
}

} // namespace saqut::backend::lowering
