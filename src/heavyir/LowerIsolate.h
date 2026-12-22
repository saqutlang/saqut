// The running thread and its isolate: the thread record, the collector epoch and the block of
// module-level variables.
#pragma once

#include "heavyir/LowerFlow.h"

namespace saqut::hir::lowering {

class IsolateAccess {
  public:
    IsolateAccess(const LowerContext &context, TypeLayout &layout, BlockFlow &flow,
                  const RuntimeDeclarations &runtime)
        : out_(context.out), b_(context.builder), lt_(context.types), layout_(layout), flow_(flow),
          runtime_(runtime) {}

    void layoutGlobals(const Module &module);
    // the loads every function makes at its entry
    void enterFunction(const Function &f);
    // The address of a global in the running isolate's block: sp & ~(stack alignment) is the thread
    // record, whose second word is the isolate, whose first word is the globals block
    // (runtime/isolate.h). The block pointer is read once per function, at its entry (a green
    // thread never changes isolate), so the optimizer sees an ordinary invariant pointer and keeps
    // a hot global in a register.
    L::Value *globalAddress(const GlobalVariable *g);
    // The running thread's record, at the aligned base of its stack (runtime/isolate.h).
    L::Value *threadRecord();
    // The collector's epoch of the thread's memory (K-109, ADR-9/1): its first word.
    L::Value *epoch();

  private:
    // The running thread's memory record: fixed for a thread's life, so one load per function is
    // enough (an unused one is removed by the optimizer).
    L::Value *loadThreadMemory();
    L::Value *loadGlobalsBlock();

    L::Module &out_;
    L::Builder &b_;
    L::TypeContext &lt_;
    TypeLayout &layout_;
    BlockFlow &flow_;
    const RuntimeDeclarations &runtime_;
    std::unordered_map<const GlobalVariable *, unsigned>
        globalIndex_; // field of the isolate globals struct
    L::Type *globalsTy_ = nullptr;
    L::Value *globalsBlock_ = nullptr; // the isolate globals block of the function being lowered
    L::Value *threadMemory_ = nullptr; // the running thread's memory record, read at function entry
};

} // namespace saqut::hir::lowering
