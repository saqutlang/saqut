// Module-level variables: all declared first, then initialized (initializers may refer to each
// other and to functions).
#pragma once

#include "backend/LoweringValues.h"

namespace saqut::backend::lowering {

class GlobalLowering {
  public:
    GlobalLowering(const LoweringContext &context, ValueLowering &values)
        : ctx_(context.llvm), out_(context.out), types_(context.types), maps_(context.maps),
          values_(values) {}

    void declareGlobal(const lir::Global &g);
    void initGlobal(const lir::Global &g);

  private:
    llvm::LLVMContext &ctx_;
    llvm::Module &out_;
    TypeMapper &types_;
    ValueMaps &maps_;
    ValueLowering &values_;
};

} // namespace saqut::backend::lowering
