// The body of one function: blocks, $variables, then the instructions in text order.
#pragma once

#include "backend/LoweringInstruction.h"

namespace saqut::backend::lowering {

class FunctionBodyLowering {
  public:
    // debug: nullptr when the module has no debug information
    FunctionBodyLowering(const LoweringContext &context, ValueLowering &values, DebugInfo *debug)
        : ctx_(context.llvm), b_(context.builder), types_(context.types), maps_(context.maps),
          values_(values), debug_(debug), shadowStack_(context),
          instructions_(context, values, shadowStack_, debug) {}

    void define(const lir::Function &f);

  private:
    // $variables: an alloca in entry (+ a DWARF local variable + the initial value).
    // mem2reg/SROA turns them into registers (SSA).
    void declareVariables(const lir::Function &f, llvm::BasicBlock *entry);
    void initializeVariables(const lir::Function &f);
    void lowerBlocks(const lir::Function &f);
    // unreachable blocks: close them with unreachable to keep the LLVM verifier happy
    void closeEmptyBlocks(const lir::Function &f);
    void setLoc(const lir::SrcLoc &loc) {
        if (debug_)
            debug_->setLoc(loc);
    }

    llvm::LLVMContext &ctx_;
    llvm::IRBuilder<> &b_;
    TypeMapper &types_;
    ValueMaps &maps_;
    ValueLowering &values_;
    DebugInfo *const debug_;
    ShadowStack shadowStack_;
    InstructionLowering instructions_;
};

} // namespace saqut::backend::lowering
