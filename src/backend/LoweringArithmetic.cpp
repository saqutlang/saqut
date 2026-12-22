// integer, floating point, comparison, select, copy and aggregate instructions
#include "backend/LoweringFamilies.h"

namespace saqut::backend::lowering {

using namespace saqut::lir;

using BO = llvm::Instruction::BinaryOps;

namespace {

static llvm::CmpInst::Predicate pred(Pred p) {
    using P = llvm::CmpInst::Predicate;
    switch (p) {
    case Pred::EQ:
        return P::ICMP_EQ;
    case Pred::NE:
        return P::ICMP_NE;
    case Pred::SLT:
        return P::ICMP_SLT;
    case Pred::SLE:
        return P::ICMP_SLE;
    case Pred::SGT:
        return P::ICMP_SGT;
    case Pred::SGE:
        return P::ICMP_SGE;
    case Pred::ULT:
        return P::ICMP_ULT;
    case Pred::ULE:
        return P::ICMP_ULE;
    case Pred::UGT:
        return P::ICMP_UGT;
    case Pred::UGE:
        return P::ICMP_UGE;
    case Pred::OEQ:
        return P::FCMP_OEQ;
    case Pred::ONE:
        return P::FCMP_ONE;
    case Pred::OLT:
        return P::FCMP_OLT;
    case Pred::OLE:
        return P::FCMP_OLE;
    case Pred::OGT:
        return P::FCMP_OGT;
    case Pred::OGE:
        return P::FCMP_OGE;
    case Pred::UNO:
        return P::FCMP_UNO;
    case Pred::ORD:
        return P::FCMP_ORD;
    case Pred::None:
        break;
    }
    return P::BAD_ICMP_PREDICATE;
}

} // namespace

llvm::Value *ArithmeticLowering::add(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateAdd(op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::sub(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateSub(op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::mul(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateMul(op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::sDiv(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateSDiv(op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::uDiv(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateUDiv(op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::sRem(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateSRem(op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::uRem(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateURem(op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::bitAnd(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateAnd(op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::bitOr(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateOr(op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::bitXor(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateXor(op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::shl(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateShl(op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::lShr(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateLShr(op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::aShr(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateAShr(op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::fAdd(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateBinOp(BO::FAdd, op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::fSub(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateBinOp(BO::FSub, op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::fMul(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateBinOp(BO::FMul, op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::fDiv(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateBinOp(BO::FDiv, op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::fRem(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateBinOp(BO::FRem, op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::fNeg(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateFNeg(op(I, 0), n);
}

llvm::Value *ArithmeticLowering::iCmp(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateICmp(pred(I.pred), op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::fCmp(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateFCmp(pred(I.pred), op(I, 0), op(I, 1), n);
}

llvm::Value *ArithmeticLowering::select(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateSelect(op(I, 0), op(I, 1), op(I, 2), n);
}

llvm::Value *ArithmeticLowering::copy(const Instruction &I) {
    return op(I, 0); // $x = copy T v  -> just a store (define() does it)
}

llvm::Value *ArithmeticLowering::extractValue(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateExtractValue(op(I, 0), I.indices, n);
}

llvm::Value *ArithmeticLowering::insertValue(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateInsertValue(op(I, 0), op(I, 1), I.indices, n);
}

} // namespace saqut::backend::lowering
