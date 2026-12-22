// The LLVM value of a LightIR operand (reading a $variable is a load).
#pragma once

#include "backend/LoweringContext.h"

namespace saqut::backend::lowering {

class ValueLowering {
  public:
    explicit ValueLowering(const LoweringContext &context)
        : ctx_(context.llvm), out_(context.out), b_(context.builder), types_(context.types),
          maps_(context.maps) {}

    llvm::Value *val(const lir::Value *v);

  private:
    llvm::LLVMContext &ctx_;
    llvm::Module &out_;
    llvm::IRBuilder<> &b_;
    TypeMapper &types_;
    ValueMaps &maps_;
};

} // namespace saqut::backend::lowering
