// Early inlining of callbacks: run before the LLVM default pipeline (docs/heavyir-lowering.md
// "Lambdanın açılması"). It works on the shape of the lowered code only, not on language concepts.
#pragma once

#include <llvm/IR/PassManager.h>

namespace saqut::backend {

// Forces inlining of every call that passes a known {function, environment} pair and of every
// call through such a pair that becomes direct. A module without such pairs is left untouched.
class CallbackInliningPass : public llvm::PassInfoMixin<CallbackInliningPass> {
  public:
    llvm::PreservedAnalyses run(llvm::Module &module, llvm::ModuleAnalysisManager &analyses);
};

// The second round of function simplification for the callers CallbackInliningPass changed. The
// pipeline gives it to a function whose call turns direct while it is simplified; these were direct
// before, and their loops kept checks and were not vectorized.
class CallbackCallerSimplificationPass
    : public llvm::PassInfoMixin<CallbackCallerSimplificationPass> {
  public:
    explicit CallbackCallerSimplificationPass(llvm::FunctionPassManager simplification)
        : simplification_(std::move(simplification)) {}
    llvm::PreservedAnalyses run(llvm::Module &module, llvm::ModuleAnalysisManager &analyses);

  private:
    llvm::FunctionPassManager simplification_;
};

} // namespace saqut::backend
