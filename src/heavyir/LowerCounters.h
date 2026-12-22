// Reference counting: what retain and release of a value of each type expand to.
#pragma once

#include "heavyir/CycleAnalysis.h"
#include "heavyir/LowerIsolate.h"
#include "heavyir/LowerValues.h"

namespace saqut::hir::lowering {

class Counters {
  public:
    Counters(const LowerContext &context, const RuntimeDeclarations &runtime, BlockFlow &flow,
             IsolateAccess &isolate, ValueBindings &values, CycleAnalysis &cycles)
        : hm_(context.source), b_(context.builder), lt_(context.types), runtime_(runtime),
          flow_(flow), isolate_(isolate), values_(values), cycles_(cycles) {}

    void retain(const Type *t, L::Value *x);
    // stamp: the epoch $variable of this release, or nullptr
    void release(const Type *t, L::Value *x, const Var *stamp = nullptr);

  private:
    void retainObject(const Type *t, L::Value *x);
    void retainString(L::Value *x);
    // A handle is counted by several threads; only the last release calls the runtime (ADR-9/6).
    void releaseHandle(L::Value *x);
    void releaseCounted(const Type *t, L::Value *x, const Var *stamp);
    void decrement(const Type *t, L::Value *x, const Var *stamp);
    L::Value *cycleCandidate(L::Value *nrc, L::Value *count, const Var *stamp);
    void whenFrozenString(L::Value *x, L::Function *call);
    bool needsCandidate(const Type *t);

    const Module &hm_;
    L::Builder &b_;
    L::TypeContext &lt_;
    const RuntimeDeclarations &runtime_;
    BlockFlow &flow_;
    IsolateAccess &isolate_;
    ValueBindings &values_;
    CycleAnalysis &cycles_;
    std::unordered_map<const Type *, bool> candidateCache_;
};

} // namespace saqut::hir::lowering
