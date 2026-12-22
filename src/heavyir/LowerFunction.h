// The body of one function: its blocks, its $variables, then its instructions in text order.
#pragma once

#include "heavyir/LowerDebugTypes.h"
#include "heavyir/LowerInstruction.h"

namespace saqut::hir::lowering {

class FunctionLowering {
  public:
    FunctionLowering(const LowerContext &context, TypeLayout &layout, BlockFlow &flow,
                     ValueBindings &values, ArrayAccess &arrays, Counters &counters,
                     DescriptorEmitter &descriptors, LiteralPool &literals,
                     const RuntimeDeclarations &runtime, IsolateAccess &isolate,
                     DebugTypes &debugTypes, const FunctionMap &funcs)
        : opts_(context.options), out_(context.out), b_(context.builder), lt_(context.types),
          layout_(layout), flow_(flow), values_(values), isolate_(isolate), debugTypes_(debugTypes),
          funcs_(funcs), instructions_(context, layout, flow, values, arrays, counters, descriptors,
                                       literals, runtime, isolate, funcs, blocks_) {}

    void define(const Function &f);

  private:
    void createBlocks(const Function &f, L::Function *lf);
    // $variables in declaration order; the initial instructions run at the start of entry
    void declareVariables(const Function &f);
    void declareVariable(const Var &v);
    // An address-taken $variable: a frame slot (an alloca, hoisted to the entry block), its address
    // kept in a LightIR $variable, the initial value stored into the slot
    void declareSlot(const Var &v);
    void describeVariable(const Var &v);
    void lowerBlock(const Block &bb);

    const LowerOptions &opts_;
    L::Module &out_;
    L::Builder &b_;
    L::TypeContext &lt_;
    TypeLayout &layout_;
    BlockFlow &flow_;
    ValueBindings &values_;
    IsolateAccess &isolate_;
    DebugTypes &debugTypes_;
    const FunctionMap &funcs_;
    BlockMap blocks_;
    InstructionLowering instructions_;
};

} // namespace saqut::hir::lowering
