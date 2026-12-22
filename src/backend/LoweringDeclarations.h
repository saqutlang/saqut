// Function declarations and their LLVM attributes.
#pragma once

#include "backend/Lowering.h"
#include "backend/LoweringContext.h"

namespace saqut::backend::lowering {

class FunctionDeclarer {
  public:
    // debug: the module has debug information
    FunctionDeclarer(const LoweringContext &context, const TargetAttrs &target, bool debug)
        : ctx_(context.llvm), out_(context.out), types_(context.types), maps_(context.maps),
          target_(target), debug_(debug) {}

    void declare(const lir::Function &f);

  private:
    void addFunctionAttributes(const lir::Function &f, llvm::Function *F);
    void addParameterAttributes(const lir::Function &f, llvm::Function *F);
    void addDefinitionAttributes(const lir::Function &f, llvm::Function *F);

    llvm::LLVMContext &ctx_;
    llvm::Module &out_;
    TypeMapper &types_;
    ValueMaps &maps_;
    const TargetAttrs &target_;
    bool debug_;
};

} // namespace saqut::backend::lowering
