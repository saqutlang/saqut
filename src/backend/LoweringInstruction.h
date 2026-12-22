// One LightIR instruction, translated by the family of its opcode.
#pragma once

#include "backend/LoweringFamilies.h"

namespace saqut::backend::lowering {

class InstructionLowering {
  public:
    InstructionLowering(const LoweringContext &context, ValueLowering &values,
                        ShadowStack &shadowStack, DebugInfo *debug)
        : arithmetic_(context, values), conversion_(context, values), decimal_(context, values),
          memory_(context, values), calls_(context, values, shadowStack),
          control_(context, values, shadowStack, debug), intrinsics_(context, values) {}

    llvm::Value *inst(const lir::Instruction &I);

  private:
    ArithmeticLowering arithmetic_;
    ConversionLowering conversion_;
    DecimalLowering decimal_;
    MemoryLowering memory_;
    CallLowering calls_;
    ControlLowering control_;
    IntrinsicLowering intrinsics_;
};

} // namespace saqut::backend::lowering
