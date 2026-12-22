// terminators, shadow stack roots and debug declarations
#include "backend/LoweringFamilies.h"
#include <llvm/IR/Constants.h>
#include <llvm/IR/MDBuilder.h>

namespace saqut::backend::lowering {

using namespace saqut::lir;

llvm::Value *ControlLowering::ret(const Instruction &I) {
    if (shadowStack_.active())
        shadowStack_.emitGcEpilogue();
    if (I.ops.empty())
        b_.CreateRetVoid();
    else
        b_.CreateRet(op(I, 0));
    return nullptr;
}

llvm::Value *ControlLowering::branch(const Instruction &I) {
    b_.CreateBr(maps_.blocks.at(I.blocks[0]));
    return nullptr;
}

llvm::Value *ControlLowering::conditionalBranch(const Instruction &I) {
    llvm::MDNode *w = nullptr;
    llvm::MDBuilder md(ctx_);
    if (I.hint == BranchHint::Likely)
        w = md.createBranchWeights(2000, 1);
    if (I.hint == BranchHint::Unlikely)
        w = md.createBranchWeights(1, 2000);
    b_.CreateCondBr(op(I, 0), maps_.blocks.at(I.blocks[0]), maps_.blocks.at(I.blocks[1]), w);
    return nullptr;
}

llvm::Value *ControlLowering::switchBranch(const Instruction &I) {
    auto *S = b_.CreateSwitch(op(I, 0), maps_.blocks.at(I.blocks[0]), I.ops.size() - 1);
    for (size_t i = 1; i < I.ops.size(); ++i)
        S->addCase(llvm::cast<llvm::ConstantInt>(op(I, i)), maps_.blocks.at(I.blocks[i]));
    return nullptr;
}

llvm::Value *ControlLowering::unreachable(const Instruction &) {
    b_.CreateUnreachable();
    return nullptr;
}

llvm::Value *ControlLowering::rootStore(const Instruction &I) {
    b_.CreateStore(op(I, 0), shadowStack_.gcSlotPtr(I.slot));
    return nullptr;
}

llvm::Value *ControlLowering::rootLoad(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateLoad(types_.ptrTy(), shadowStack_.gcSlotPtr(I.slot), n);
}

llvm::Value *ControlLowering::debugDeclare(const Instruction &I) {
    if (debug_)
        debug_->declareInstruction(I, op(I, 0));
    return nullptr;
}

} // namespace saqut::backend::lowering
