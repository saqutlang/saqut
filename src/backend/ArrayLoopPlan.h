// What ArrayLoopVersioningPass may take out of one loop: the reads of array headers it can do once
// in front of the loop and the bounds checks whose index stays inside the array in every iteration.
#pragma once

#include <llvm/ADT/SmallVector.h>
#include <llvm/Analysis/LoopInfo.h>
#include <llvm/Analysis/ScalarEvolution.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/Instructions.h>

namespace saqut::backend {

// One `if (index >= length) panic` of the loop. `start` is the index of the first iteration and
// `step` what each iteration adds; `narrow` is the width the index is computed in, 32 or 64.
struct BoundsCheck {
    llvm::CondBrInst *branch = nullptr;
    unsigned inLoopSuccessor = 0;
    llvm::Value *length = nullptr;
    const llvm::SCEV *start = nullptr;
    int64_t step = 0;
    unsigned narrow = 64;
};

// The latch goes on while `next < bound` (`step` > 0) or `next > bound` (`step` < 0), signed, where
// `next` is `first` after the first iteration and moves by `step` in `width` bits. Used when the
// number of iterations cannot be told without knowing that `next` does not wrap, which the proof in
// front of the loop checks.
struct LatchBound {
    const llvm::SCEV *first = nullptr;
    llvm::Value *bound = nullptr;
    int64_t step = 0;
    unsigned width = 64;
};

struct ArrayLoopPlan {
    llvm::Loop *loop = nullptr;
    // how often the latch goes back: `backedgeCount`, or, when that is null, from `latch`
    const llvm::SCEV *backedgeCount = nullptr;
    LatchBound latch;
    llvm::SmallVector<llvm::LoadInst *, 8> headerLoads;
    llvm::SmallVector<BoundsCheck, 4> checks;
};

// True when `plan` is filled and worth a second copy of the loop.
bool planArrayLoop(llvm::Loop &loop, llvm::ScalarEvolution &evolution, llvm::DominatorTree &tree,
                   ArrayLoopPlan &plan);

} // namespace saqut::backend
