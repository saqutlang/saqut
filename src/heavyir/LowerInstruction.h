// One HeavyIR instruction, expanded in place by the family of its opcode.
#pragma once

#include "heavyir/LowerFamilies.h"

namespace saqut::hir::lowering {

class InstructionLowering {
  public:
    InstructionLowering(const LowerContext &context, TypeLayout &layout, BlockFlow &flow,
                        ValueBindings &values, ArrayAccess &arrays, Counters &counters,
                        DescriptorEmitter &descriptors, LiteralPool &literals,
                        const RuntimeDeclarations &runtime, IsolateAccess &isolate,
                        const FunctionMap &funcs, const BlockMap &blocks)
        : arithmetic_(context, values, layout, flow),
          object_(context, values, layout, flow, descriptors, runtime, isolate),
          string_(context, values, layout, flow, arrays, literals, runtime),
          array_(context, values, layout, flow, arrays, counters, descriptors, runtime),
          counter_(context, values, counters, isolate),
          call_(context, values, layout, flow, descriptors, runtime, funcs),
          reference_(context, values, layout, runtime),
          control_(context, values, flow, runtime, isolate, blocks) {}

    void lower(const Instruction &I);

  private:
    ArithmeticLowering arithmetic_;
    ObjectLowering object_;
    StringLowering string_;
    ArrayLowering array_;
    CounterLowering counter_;
    CallLowering call_;
    ReferenceLowering reference_;
    ControlLowering control_;
};

} // namespace saqut::hir::lowering
