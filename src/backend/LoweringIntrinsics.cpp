// intrinsics
#include "backend/LoweringFamilies.h"
#include <llvm/IR/InlineAsm.h>
#include <llvm/IR/Intrinsics.h>

namespace saqut::backend::lowering {

using namespace saqut::lir;

llvm::Value *IntrinsicLowering::unary(llvm::Intrinsic::ID id, const Instruction &I) {
    return b_.CreateUnaryIntrinsic(id, op(I, 0), nullptr, I.name);
}

llvm::Value *IntrinsicLowering::binary(llvm::Intrinsic::ID id, const Instruction &I) {
    return b_.CreateBinaryIntrinsic(id, op(I, 0), op(I, 1), nullptr, I.name);
}

llvm::Value *IntrinsicLowering::withFalse(llvm::Intrinsic::ID id, const Instruction &I) {
    return b_.CreateIntrinsic(id, {op(I, 0)->getType()}, {op(I, 0), b_.getFalse()}, nullptr,
                              I.name);
}

llvm::Value *IntrinsicLowering::intrinsic(const Instruction &I) {
    switch (I.intrin) {
    case Intrin::Memcpy:
        b_.CreateMemCpy(op(I, 0), llvm::MaybeAlign(), op(I, 1), llvm::MaybeAlign(), op(I, 2));
        return nullptr;
    case Intrin::Memmove:
        b_.CreateMemMove(op(I, 0), llvm::MaybeAlign(), op(I, 1), llvm::MaybeAlign(), op(I, 2));
        return nullptr;
    case Intrin::Memset:
        b_.CreateMemSet(op(I, 0), op(I, 1), op(I, 2), llvm::MaybeAlign());
        return nullptr;
    case Intrin::Sqrt:
        return unary(llvm::Intrinsic::sqrt, I);
    case Intrin::FAbs:
        return unary(llvm::Intrinsic::fabs, I);
    case Intrin::Floor:
        return unary(llvm::Intrinsic::floor, I);
    case Intrin::Ceil:
        return unary(llvm::Intrinsic::ceil, I);
    case Intrin::Round:
        return unary(llvm::Intrinsic::round, I);
    case Intrin::FTrunc:
        return unary(llvm::Intrinsic::trunc, I);
    case Intrin::Fma:
        return b_.CreateIntrinsic(llvm::Intrinsic::fma, {op(I, 0)->getType()},
                                  {op(I, 0), op(I, 1), op(I, 2)}, nullptr, I.name);
    case Intrin::FMin:
        return binary(llvm::Intrinsic::minnum, I);
    case Intrin::FMax:
        return binary(llvm::Intrinsic::maxnum, I);
    case Intrin::Abs:
        return withFalse(llvm::Intrinsic::abs, I);
    case Intrin::SMin:
        return binary(llvm::Intrinsic::smin, I);
    case Intrin::SMax:
        return binary(llvm::Intrinsic::smax, I);
    case Intrin::UMin:
        return binary(llvm::Intrinsic::umin, I);
    case Intrin::UMax:
        return binary(llvm::Intrinsic::umax, I);
    case Intrin::Ctpop:
        return unary(llvm::Intrinsic::ctpop, I);
    case Intrin::Ctlz:
        return withFalse(llvm::Intrinsic::ctlz, I);
    case Intrin::Cttz:
        return withFalse(llvm::Intrinsic::cttz, I);
    case Intrin::Bswap:
        return unary(llvm::Intrinsic::bswap, I);
    case Intrin::SAddOv:
        return binary(llvm::Intrinsic::sadd_with_overflow, I);
    case Intrin::UAddOv:
        return binary(llvm::Intrinsic::uadd_with_overflow, I);
    case Intrin::SSubOv:
        return binary(llvm::Intrinsic::ssub_with_overflow, I);
    case Intrin::USubOv:
        return binary(llvm::Intrinsic::usub_with_overflow, I);
    case Intrin::SMulOv:
        return binary(llvm::Intrinsic::smul_with_overflow, I);
    case Intrin::UMulOv:
        return binary(llvm::Intrinsic::umul_with_overflow, I);
    case Intrin::Trap:
        b_.CreateIntrinsic(llvm::Intrinsic::trap, {});
        return nullptr;
    case Intrin::DebugTrap:
        b_.CreateIntrinsic(llvm::Intrinsic::debugtrap, {});
        return nullptr;
    case Intrin::Expect:
        return b_.CreateIntrinsic(llvm::Intrinsic::expect, {op(I, 0)->getType()},
                                  {op(I, 0), op(I, 1)}, nullptr, I.name);
    case Intrin::Assume:
        b_.CreateAssumption(op(I, 0));
        return nullptr;
    case Intrin::Prefetch:
        return prefetch(I);
    case Intrin::ReadCycleCounter:
        return b_.CreateIntrinsic(llvm::Intrinsic::readcyclecounter, {}, {}, nullptr, I.name);
    case Intrin::StackPointer:
        return stackPointer(I);
    }
    return nullptr;
}

llvm::Value *IntrinsicLowering::prefetch(const Instruction &I) {
    // ops: ptr, rw (0 read / 1 write), locality (0..3)
    auto *rw = b_.CreateSExtOrTrunc(op(I, 1), b_.getInt32Ty());
    auto *loc = b_.CreateSExtOrTrunc(op(I, 2), b_.getInt32Ty());
    b_.CreateIntrinsic(llvm::Intrinsic::prefetch, {types_.ptrTy()},
                       {op(I, 0), rw, loc, b_.getInt32(1)});
    return nullptr;
}

llvm::Value *IntrinsicLowering::stackPointer(const Instruction &I) {
    // inline asm without side effects: the optimizer may hoist and share it (llvm.stacksave could
    // not be)
    auto *asmType = llvm::FunctionType::get(types_.ptrTy(), {}, false);
    auto *readSp = llvm::InlineAsm::get(asmType, "movq %rsp, $0", "=r", /*hasSideEffects=*/false);
    llvm::CallInst *call = b_.CreateCall(asmType, readSp, {}, I.name);
    call->setDoesNotAccessMemory(); // pure: LICM and GVN may move and merge it
    call->setDoesNotThrow();
    call->addFnAttr(llvm::Attribute::WillReturn);
    return call;
}

} // namespace saqut::backend::lowering
