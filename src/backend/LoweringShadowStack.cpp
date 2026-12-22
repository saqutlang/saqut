#include "backend/LoweringShadowStack.h"
#include <llvm/IR/Constants.h>

namespace saqut::backend::lowering {

using namespace saqut::lir;

void ShadowStack::emitGcPrologue(const Function &f, llvm::Function *F, DebugInfo *debug) {
    gcFrameTy_ = llvm::StructType::get(
        ctx_, {types_.ptrTy(), types_.i64(), llvm::ArrayType::get(types_.ptrTy(), f.gcSlots)});
    b_.SetInsertPoint(&F->getEntryBlock());
    if (debug)
        debug->setLoc(f.loc);
    gcFrame_ = b_.CreateAlloca(gcFrameTy_, nullptr, "gc.frame");
    auto *ctx = F->getArg(f.gcCtxArg);
    context_ = ctx;
    auto *prev = b_.CreateLoad(types_.ptrTy(), ctx, "gc.prev");
    b_.CreateStore(prev, b_.CreateStructGEP(gcFrameTy_, gcFrame_, 0));
    b_.CreateStore(llvm::ConstantInt::get(types_.i64(), f.gcSlots),
                   b_.CreateStructGEP(gcFrameTy_, gcFrame_, 1));
    b_.CreateStore(llvm::Constant::getNullValue(llvm::ArrayType::get(types_.ptrTy(), f.gcSlots)),
                   b_.CreateStructGEP(gcFrameTy_, gcFrame_, 2));
    b_.CreateStore(gcFrame_, ctx);
}

void ShadowStack::emitGcEpilogue() {
    auto *prev = b_.CreateLoad(types_.ptrTy(), b_.CreateStructGEP(gcFrameTy_, gcFrame_, 0));
    b_.CreateStore(prev, context_);
}

llvm::Value *ShadowStack::gcSlotPtr(unsigned slot) {
    return b_.CreateInBoundsGEP(gcFrameTy_, gcFrame_,
                                {b_.getInt32(0), b_.getInt32(2), b_.getInt32(slot)});
}

} // namespace saqut::backend::lowering
