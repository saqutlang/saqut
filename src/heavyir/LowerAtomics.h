// `atomic<T>`: runtime calls that become LLVM atomics.
#pragma once

#include "heavyir/LowerValues.h"

namespace saqut::hir::lowering {

// The operations of `atomic<T>` are LLVM atomics on the word behind the handle's header
// (runtime/atomic.cpp), as wide as T: `rt_atomic_load32`, `rt_atomic_add_u32`, ...
class AtomicLowering {
  public:
    AtomicLowering(const LowerContext &context, ValueBindings &values, BlockFlow &flow)
        : opts_(context.options), b_(context.builder), lt_(context.types), values_(values),
          flow_(flow) {}

    // false: the call is not one of them
    bool atomicOperation(const Instruction &I);

  private:
    // `add` / `sub` under `--debug`: an overflow panics and leaves the value as it was.
    void checkedUpdate(L::Value *word, L::Value *amount, bool adds, bool isSigned);

    const LowerOptions &opts_;
    L::Builder &b_;
    L::TypeContext &lt_;
    ValueBindings &values_;
    BlockFlow &flow_;
};

} // namespace saqut::hir::lowering
