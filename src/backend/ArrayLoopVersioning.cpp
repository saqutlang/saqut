// The transforming half of ArrayLoopVersioning. In front of the loop:
//   arrays:  every array pointer of a header load is not null, else the loop as written
//   ranges:  read the headers once; first and last index of every check lie inside the array,
//            else the loop as written
// and a copy of the loop that uses the values read and does not check.
#include "backend/ArrayLoopVersioning.h"
#include "backend/ArrayLoopPlan.h"
#include "support/CompilerMutation.h"

#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/Analysis/ScalarEvolutionExpressions.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/MDBuilder.h>
#include <llvm/Transforms/Utils/BasicBlockUtils.h>
#include <llvm/Transforms/Utils/Cloning.h>
#include <llvm/Transforms/Utils/LoopSimplify.h>
#include <llvm/Transforms/Utils/LoopUtils.h>
#include <llvm/Transforms/Utils/ScalarEvolutionExpander.h>

namespace saqut::backend {
namespace {

constexpr const char *kVersionedMark = "saqut.loop.versioned";
// more iterations than this fail the proof, so `step * iterations` cannot overflow
constexpr uint64_t kMaximumBackedgeCount = uint64_t(1) << 31;

// The block that computes the proof and branches to one of the two loops.
struct Proof {
    llvm::BasicBlock *block = nullptr;
    llvm::Value *holds = nullptr;
    llvm::ValueToValueMapTy headerValues; // header load of the loop -> the value read in front
};

llvm::Value *arraysAreThere(llvm::IRBuilder<> &builder, const ArrayLoopPlan &plan) {
    llvm::Value *all = builder.getTrue();
    for (llvm::LoadInst *load : plan.headerLoads) {
        auto *field = llvm::cast<llvm::GetElementPtrInst>(load->getPointerOperand());
        all = builder.CreateAnd(all, builder.CreateIsNotNull(field->getPointerOperand()));
    }
    return all;
}

void readHeaders(llvm::IRBuilder<> &builder, const ArrayLoopPlan &plan, Proof &proof) {
    for (llvm::LoadInst *load : plan.headerLoads) {
        llvm::Instruction *field =
            llvm::cast<llvm::Instruction>(load->getPointerOperand())->clone();
        builder.Insert(field);
        llvm::Instruction *value = load->clone();
        value->setOperand(0, field);
        builder.Insert(value);
        proof.headerValues[load] = value;
    }
}

// The first and the last index of `check` both lie in [0, length). Between them the index is
// monotone, so every iteration does. A first index inside an array leaves room in i64 for the
// rest of the way; a 32-bit index that also stays below INT32_MAX never wraps.
llvm::Value *indexStaysInside(llvm::IRBuilder<> &builder, const BoundsCheck &check,
                              llvm::Value *start, llvm::Value *backedgeCount, Proof &proof) {
    llvm::Value *first = builder.CreateSExt(start, builder.getInt64Ty());
    int64_t step = compilerMutation() == 726 ? std::abs(check.step) // mutation 726: a falling index
                                             : check.step;          // is taken for a rising one
    llvm::Value *last =
        builder.CreateAdd(first, builder.CreateMul(backedgeCount, builder.getInt64(step)));
    llvm::Value *length = proof.headerValues.count(check.length)
                              ? static_cast<llvm::Value *>(proof.headerValues[check.length])
                              : check.length;
    // unsigned: a negative index is above every length
    llvm::CmpInst::Predicate below = llvm::CmpInst::ICMP_ULT;
    if (compilerMutation() == 721) // mutation 721: the length itself passes
        below = llvm::CmpInst::ICMP_ULE;
    if (compilerMutation() == 722) // mutation 722: a negative first index passes
        below = llvm::CmpInst::ICMP_SLT;
    llvm::Value *inside = builder.CreateAnd(builder.CreateICmp(below, first, length),
                                            builder.CreateICmp(below, last, length));
    if (check.narrow == 32) {
        llvm::Value *largest = builder.getInt64(INT32_MAX);
        inside = builder.CreateAnd(inside, builder.CreateICmpSLE(first, largest));
        inside = builder.CreateAnd(inside, builder.CreateICmpSLE(last, largest));
    }
    return inside;
}

// How often the latch goes back, as i64; narrows `holds` to what that number needs.
llvm::Value *backedgesTaken(llvm::IRBuilder<> &builder, const ArrayLoopPlan &plan,
                            llvm::SCEVExpander &expander, llvm::Instruction *before,
                            llvm::Value *&holds) {
    if (plan.backedgeCount != nullptr) {
        llvm::Value *count =
            expander.expandCodeFor(plan.backedgeCount, plan.backedgeCount->getType(), before);
        builder.SetInsertPoint(before);
        return builder.CreateZExt(count, builder.getInt64Ty());
    }
    const LatchBound &latch = plan.latch;
    llvm::Value *first = expander.expandCodeFor(latch.first, latch.first->getType(), before);
    builder.SetInsertPoint(before);
    first = builder.CreateSExt(first, builder.getInt64Ty());
    llvm::Value *bound = builder.CreateSExt(latch.bound, builder.getInt64Ty());
    // `next` cannot wrap on its way to `bound`: the last value before it can take one more step
    bool rising = latch.step > 0;
    int64_t size = rising ? latch.step : -latch.step;
    if (rising) {
        int64_t largest = latch.width == 32 ? INT32_MAX : INT64_MAX;
        holds = builder.CreateAnd(
            holds, builder.CreateICmpSLE(bound, builder.getInt64(largest - size + 1)));
    } else {
        int64_t smallest = latch.width == 32 ? INT32_MIN : INT64_MIN;
        holds = builder.CreateAnd(
            holds, builder.CreateICmpSGE(bound, builder.getInt64(smallest + size - 1)));
    }
    llvm::Value *goes =
        rising ? builder.CreateICmpSLT(first, bound) : builder.CreateICmpSGT(first, bound);
    llvm::Value *distance =
        rising ? builder.CreateSub(bound, first) : builder.CreateSub(first, bound);
    distance = builder.CreateSub(distance, builder.getInt64(1));
    llvm::Value *count = builder.CreateAdd(builder.CreateUDiv(distance, builder.getInt64(size)),
                                           builder.getInt64(1));
    if (!rising && compilerMutation() == 735) // mutation 735: a falling loop's last step is lost
        count = builder.CreateSub(count, builder.getInt64(1));
    return builder.CreateSelect(goes, count, builder.getInt64(0));
}

// Fills `proof.block` (empty, without a terminator). False when an expression cannot be rebuilt
// there.
bool buildProof(const ArrayLoopPlan &plan, llvm::ScalarEvolution &evolution,
                llvm::Instruction *before, Proof &proof) {
    llvm::SCEVExpander expander(evolution, "saqut.range");
    const llvm::SCEV *iterations =
        plan.backedgeCount != nullptr ? plan.backedgeCount : plan.latch.first;
    if (!expander.isSafeToExpandAt(iterations, before))
        return false;
    for (const BoundsCheck &check : plan.checks)
        if (!expander.isSafeToExpandAt(check.start, before))
            return false;
    llvm::IRBuilder<> builder(before);
    readHeaders(builder, plan, proof);
    llvm::Value *latchHolds = builder.getTrue();
    llvm::Value *count = backedgesTaken(builder, plan, expander, before, latchHolds);
    llvm::Value *holds = builder.CreateAnd(
        latchHolds, builder.CreateICmpULT(count, builder.getInt64(kMaximumBackedgeCount)));
    if (compilerMutation() == 725) // mutation 725: the last iteration is left out of the proof
        count = builder.CreateSub(count, builder.getInt64(1));
    for (const BoundsCheck &check : plan.checks) {
        llvm::Value *start = expander.expandCodeFor(check.start, check.start->getType(), before);
        builder.SetInsertPoint(before);
        holds = builder.CreateAnd(holds, indexStaysInside(builder, check, start, count, proof));
    }
    if (compilerMutation() == 720) // mutation 720: nothing is proved, the checks go anyway
        holds = builder.getTrue();
    proof.holds = builder.CreateFreeze(holds);
    return true;
}

// The exits of the loop get the copy's blocks as new predecessors.
void joinExits(llvm::Loop &loop, llvm::ValueToValueMapTy &copies) {
    llvm::SmallVector<llvm::BasicBlock *, 8> exits;
    loop.getUniqueExitBlocks(exits);
    for (llvm::BasicBlock *exit : exits)
        for (llvm::PHINode &phi : exit->phis()) {
            unsigned incoming = phi.getNumIncomingValues();
            for (unsigned i = 0; i < incoming; ++i) {
                llvm::BasicBlock *from = phi.getIncomingBlock(i);
                if (!loop.contains(from))
                    continue;
                llvm::Value *value = phi.getIncomingValue(i);
                llvm::Value *copy = copies.lookup(value);
                phi.addIncoming(copy != nullptr ? copy : value,
                                llvm::cast<llvm::BasicBlock>(copies[from]));
            }
        }
}

// The copy uses the values read in front of the loop and takes every proved check's way on.
void uncheck(const ArrayLoopPlan &plan, llvm::ValueToValueMapTy &copies, Proof &proof) {
    for (const BoundsCheck &check : plan.checks) {
        auto *branch = llvm::cast<llvm::CondBrInst>(copies[check.branch]);
        branch->setCondition(
            llvm::ConstantInt::getBool(branch->getContext(), check.inLoopSuccessor == 0));
    }
    for (llvm::LoadInst *load : plan.headerLoads) {
        auto *copy = llvm::cast<llvm::Instruction>(copies[load]);
        copy->replaceAllUsesWith(proof.headerValues[load]);
        copy->eraseFromParent();
    }
}

void markVersioned(llvm::Loop &loop) {
    llvm::LLVMContext &context = loop.getHeader()->getContext();
    llvm::MDNode *mark = llvm::MDNode::get(context, {llvm::MDString::get(context, kVersionedMark)});
    llvm::MDNode *id = llvm::makePostTransformationMetadata(context, loop.getLoopID(), {}, {mark});
    loop.setLoopID(id);
}

bool version(const ArrayLoopPlan &plan, llvm::LoopInfo &loops, llvm::DominatorTree &tree,
             llvm::ScalarEvolution &evolution) {
    llvm::Loop &loop = *plan.loop;
    llvm::BasicBlock *front = loop.getLoopPreheader();
    // front -> arrays -> ranges -> the loop as written (its new preheader), for now
    llvm::BasicBlock *arrays =
        llvm::SplitBlock(front, front->getTerminator(), &tree, &loops, nullptr, "saqut.arrays");
    llvm::BasicBlock *ranges =
        llvm::SplitBlock(arrays, arrays->getTerminator(), &tree, &loops, nullptr, "saqut.ranges");
    llvm::BasicBlock *written =
        llvm::SplitBlock(ranges, ranges->getTerminator(), &tree, &loops, nullptr, "saqut.checked");
    Proof proof;
    proof.block = ranges;
    if (!buildProof(plan, evolution, ranges->getTerminator(), proof))
        return false;
    llvm::ValueToValueMapTy copies;
    llvm::SmallVector<llvm::BasicBlock *, 16> blocks;
    llvm::Loop *copy = llvm::cloneLoopWithPreheader(written, ranges, &loop, copies, ".unchecked",
                                                    &loops, &tree, blocks);
    llvm::remapInstructionsInBlocks(blocks, copies);
    joinExits(loop, copies);
    uncheck(plan, copies, proof);
    llvm::MDBuilder metadata(front->getContext());
    llvm::MDNode *likely = metadata.createLikelyBranchWeights();
    llvm::IRBuilder<> builder(arrays->getTerminator());
    builder.CreateCondBr(arraysAreThere(builder, plan), ranges, written, likely);
    arrays->getTerminator()->eraseFromParent();
    builder.SetInsertPoint(ranges->getTerminator());
    auto *unchecked = llvm::cast<llvm::BasicBlock>(copies[written]);
    builder.CreateCondBr(proof.holds, unchecked, written, likely);
    ranges->getTerminator()->eraseFromParent();
    markVersioned(loop);
    markVersioned(*copy);
    return true;
}

// Versions one loop of `function` that has not been versioned yet. The analyses are stale after.
bool versionOneLoop(llvm::Function &function, llvm::FunctionAnalysisManager &analyses,
                    llvm::SmallPtrSetImpl<llvm::BasicBlock *> &refused) {
    auto &loops = analyses.getResult<llvm::LoopAnalysis>(function);
    auto &tree = analyses.getResult<llvm::DominatorTreeAnalysis>(function);
    auto &evolution = analyses.getResult<llvm::ScalarEvolutionAnalysis>(function);
    for (llvm::Loop *loop : loops.getLoopsInPreorder()) {
        if (!loop->isInnermost() || refused.contains(loop->getHeader()) ||
            llvm::findOptionMDForLoop(loop, kVersionedMark) != nullptr)
            continue;
        refused.insert(loop->getHeader());
        ArrayLoopPlan plan;
        if (!planArrayLoop(*loop, evolution, tree, plan))
            continue;
        version(plan, loops, tree, evolution);
        return true; // the function changed even when the proof could not be built
    }
    return false;
}

} // namespace

llvm::PreservedAnalyses ArrayLoopVersioningPass::run(llvm::Function &function,
                                                     llvm::FunctionAnalysisManager &analyses) {
    {
        auto &loops = analyses.getResult<llvm::LoopAnalysis>(function);
        auto &tree = analyses.getResult<llvm::DominatorTreeAnalysis>(function);
        auto &evolution = analyses.getResult<llvm::ScalarEvolutionAnalysis>(function);
        if (loops.empty())
            return llvm::PreservedAnalyses::all();
        for (llvm::Loop *loop : loops) {
            llvm::simplifyLoop(loop, &tree, &loops, &evolution, nullptr, nullptr, false);
            llvm::formLCSSARecursively(*loop, tree, &loops, &evolution);
        }
        analyses.invalidate(function, llvm::PreservedAnalyses::none());
    }
    llvm::SmallPtrSet<llvm::BasicBlock *, 16> refused;
    while (versionOneLoop(function, analyses, refused))
        analyses.invalidate(function, llvm::PreservedAnalyses::none());
    return llvm::PreservedAnalyses::none();
}

} // namespace saqut::backend
