// Array loops: header reads and bounds checks move in front of an innermost loop by versioning it
// (docs/heavyir-lowering.md "Array loop versioning"). It works on the shape of the lowered code
// only. The loop as written stays and runs whenever the proof made in front of it fails, so a
// program that leaves an array panics at the same access after the same effects.
#pragma once

#include <llvm/IR/PassManager.h>

namespace saqut::backend {

class ArrayLoopVersioningPass : public llvm::PassInfoMixin<ArrayLoopVersioningPass> {
  public:
    llvm::PreservedAnalyses run(llvm::Function &function, llvm::FunctionAnalysisManager &analyses);
};

} // namespace saqut::backend
